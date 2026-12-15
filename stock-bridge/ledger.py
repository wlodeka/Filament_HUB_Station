"""Durable accounting. A sent request is never replayed."""
import json
import sqlite3


class Ledger:
    def __init__(self, path, identity, observe=False):
        self.observe = observe
        self.db = sqlite3.connect(path)
        self.db.row_factory = sqlite3.Row
        self.db.executescript("""
            PRAGMA journal_mode=WAL;
            PRAGMA synchronous=FULL;
            PRAGMA busy_timeout=2000;
            CREATE TABLE IF NOT EXISTS target (id INTEGER PRIMARY KEY CHECK(id=1), value TEXT);
            CREATE TABLE IF NOT EXISTS assignment (
                channel INTEGER PRIMARY KEY, spool INTEGER NOT NULL UNIQUE,
                uid TEXT NOT NULL, metadata TEXT NOT NULL);
            CREATE TABLE IF NOT EXISTS assign_intent (
                channel INTEGER PRIMARY KEY, spool INTEGER, uid TEXT, metadata TEXT);
            CREATE TABLE IF NOT EXISTS session (
                id INTEGER PRIMARY KEY, filename TEXT, phase TEXT, reason TEXT DEFAULT '',
                created TEXT DEFAULT CURRENT_TIMESTAMP, outcome TEXT DEFAULT '');
            CREATE TABLE IF NOT EXISTS usage (
                session INTEGER, channel INTEGER, spool INTEGER, baseline REAL,
                net_mm REAL DEFAULT 0, billed_mm REAL DEFAULT 0, status TEXT DEFAULT 'open',
                part INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (session, channel, part));
        """)
        with self.db:
            row = self.db.execute("SELECT value FROM target").fetchone()
            if row and row[0] != identity:
                raise ValueError("Database belongs to different printer or Spoolman origin")
            self.db.execute("INSERT OR IGNORE INTO target VALUES (1,?)", (identity,))
            if 'part' not in {r['name'] for r in self.db.execute("PRAGMA table_info(usage)")}:
                self.db.execute("ALTER TABLE usage RENAME TO usage_beta2")
                self.db.execute("""CREATE TABLE usage (
                    session INTEGER, channel INTEGER, spool INTEGER, baseline REAL,
                    net_mm REAL DEFAULT 0, billed_mm REAL DEFAULT 0, status TEXT DEFAULT 'open',
                    part INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (session, channel, part))""")
                self.db.execute("""INSERT INTO usage (session,channel,spool,baseline,net_mm,billed_mm,status)
                                   SELECT session,channel,spool,baseline,net_mm,billed_mm,status FROM usage_beta2""")
                self.db.execute("DROP TABLE usage_beta2")
            if 'loaded' not in {r['name'] for r in self.db.execute("PRAGMA table_info(assignment)")}:
                self.db.execute("ALTER TABLE assignment ADD COLUMN loaded INTEGER NOT NULL DEFAULT 1")
            self.db.execute("""UPDATE session SET phase='review', reason='Bridge restarted'
                               WHERE phase='tracking'""")
            self.db.execute("""UPDATE usage SET status='review'
                               WHERE status='sending' OR (status IN ('open','pending') AND
                               session IN (SELECT id FROM session WHERE phase='review'))""")

    def assignments(self):
        return {r['channel']: dict(r) for r in self.db.execute("SELECT * FROM assignment")}

    def intents(self):
        return [dict(r) for r in self.db.execute("SELECT * FROM assign_intent")]

    def intent(self, channel, spool, uid, metadata):
        with self.db:
            self.db.execute("INSERT OR REPLACE INTO assign_intent VALUES (?,?,?,?)",
                            (channel, spool, uid, json.dumps(metadata)))

    def assigned(self, channel, loaded=False):
        with self.db:
            cursor = self.db.execute("""INSERT INTO assignment(channel,spool,uid,metadata,loaded)
                SELECT channel,spool,uid,metadata,? FROM assign_intent WHERE channel=?
                ON CONFLICT(channel) DO UPDATE SET spool=excluded.spool,
                uid=excluded.uid,metadata=excluded.metadata,loaded=excluded.loaded""", (loaded, channel))
            if cursor.rowcount != 1:
                raise RuntimeError("Missing assignment intent")
            self.db.execute("DELETE FROM assign_intent WHERE channel=?", (channel,))

    def clear_intent(self, channel):
        with self.db:
            self.db.execute("DELETE FROM assign_intent WHERE channel=?", (channel,))

    def start(self, filename, assignments, baselines):
        with self.db:
            sid = self.db.execute("INSERT INTO session(filename,phase) VALUES (?,'tracking')",
                                  (filename,)).lastrowid
            self.db.executemany("INSERT INTO usage(session,channel,spool,baseline) VALUES (?,?,?,?)",
                                [(sid, e, assignments.get(e, {}).get('spool'), baselines.get(e))
                                 for e in range(4)])
        return sid

    def confirm_loaded(self, channel):
        with self.db:
            self.db.execute("UPDATE assignment SET loaded=1 WHERE channel=?", (channel,))

    def unload(self, channel):
        with self.db:
            self.db.execute("DELETE FROM assignment WHERE channel=?", (channel,))

    def splice(self, sid, channel, part, spool, baseline):
        with self.db:
            self.db.execute("INSERT INTO usage(session,channel,part,spool,baseline) VALUES (?,?,?,?,?)",
                            (sid, channel, part, spool, baseline))

    def add(self, sid, channel, delta, part=0):
        with self.db:
            self.db.execute("UPDATE usage SET net_mm=net_mm+? WHERE session=? AND channel=? AND part=?",
                            (delta, sid, channel, part))

    def finish(self, sid, reason='', outcome=''):
        with self.db:
            self.db.execute("UPDATE session SET phase=?, reason=?, outcome=? WHERE id=?",
                            ('review' if reason else 'closed', reason, outcome, sid))
            self.db.execute("""UPDATE usage SET status=CASE WHEN ?!='' THEN 'review'
                            WHEN spool IS NULL AND abs(net_mm)>0.00001 THEN 'unassigned'
                            WHEN abs(net_mm)>0.00001 THEN ? ELSE 'empty' END
                            WHERE session=? AND status='open'""",
                            (reason, 'observed' if self.observe else 'pending', sid))

    def pending(self):
        return self.db.execute("SELECT * FROM usage WHERE status='pending' ORDER BY session,channel,part").fetchall()

    def unresolved(self, spool, through):
        # A session rejected before settlement never produced a pending PUT.
        # This includes old beta.3/4 observe failures. A review in a closed
        # session may instead be an unacknowledged write: keep it blocking.
        return self.db.execute("""SELECT 1 FROM usage u LEFT JOIN session s ON s.id=u.session
                                  WHERE u.spool=? AND u.session<=? AND
                                  (u.status='sending' OR (u.status='review' AND
                                   (u.session=? OR s.phase IS NOT 'review'))) LIMIT 1""",
                               (spool, through, through)).fetchone()

    def claim(self, row):
        with self.db:
            return self.db.execute("""UPDATE usage SET status='sending' WHERE session=?
                AND channel=? AND part=? AND status='pending'""",
                (row['session'], row['channel'], row['part'])).rowcount == 1

    def claim_group(self, rows):
        with self.db:
            if any(not self.db.execute("SELECT 1 FROM usage WHERE session=? AND channel=? AND part=? AND status='pending'",
                                       (r['session'], r['channel'], r['part'])).fetchone() for r in rows):
                return False
            self.db.executemany("UPDATE usage SET status='sending' WHERE session=? AND channel=? AND part=?",
                                [(r['session'], r['channel'], r['part']) for r in rows])
            return True

    def state(self, row, state, billed=0):
        with self.db:
            self.db.execute("UPDATE usage SET status=?, billed_mm=? WHERE session=? AND channel=? AND part=?",
                            (state, billed, row['session'], row['channel'], row['part']))

    def correction_started(self, spool):
        with self.db:
            self.db.execute("""UPDATE usage SET status='review' WHERE spool=?
                            AND status IN ('pending','open')""", (spool,))

    def correction_done(self, spool):
        with self.db:
            self.db.execute("""UPDATE usage SET status='covered_by_weight' WHERE spool=?
                            AND status IN ('pending','review') AND session NOT IN
                            (SELECT id FROM session WHERE phase='tracking')""", (spool,))

    def recent(self):
        return [dict(r) for r in self.db.execute("""SELECT s.id,s.filename,s.phase,s.reason,
            s.created,s.outcome,u.channel,u.part,u.spool,u.net_mm,u.billed_mm,u.status
            FROM session s LEFT JOIN usage u ON s.id=u.session
            ORDER BY s.id DESC,u.channel,u.part LIMIT 32""")]
