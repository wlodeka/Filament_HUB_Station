#!/bin/sh
# Run from the existing Stock Bridge Compose directory. The caller's umask is unchanged.
set -eu
zip=stock-bridge-v1.1.1.zip
test -f .env && test -f compose.yaml && test -f "$zip" || {
    echo 'Expected the ZIP, compose.yaml and .env in the Stock Bridge directory.' >&2
    exit 1
}
unzip -tq "$zip"
test -n "$(docker compose ps -q stock-bridge)" || {
    echo 'Running Stock Bridge service not found. Check Compose project name.' >&2
    exit 1
}
umask 077
backup=$(mktemp -d ../fhs-before-1.1.1.XXXXXX)
echo "Backup: $backup"
cp .env compose.yaml Dockerfile requirements.txt bridge.py ledger.py motion.py "$backup/"
if test -f .dockerignore; then cp .dockerignore "$backup/"; fi
# SQLite backup reads a consistent snapshot including committed WAL pages.
docker compose exec -T stock-bridge python -c '
import os, sqlite3, sys
source = sqlite3.connect("file:" + os.environ.get("FHS_DB", "/data/bridge.db") + "?mode=ro", uri=True)
if source.execute("SELECT 1 FROM session WHERE phase=?", ("tracking",)).fetchone():
    sys.exit("Active print session. Wait for settlement.")
if source.execute("SELECT 1 FROM usage WHERE status IN (?,?)", ("pending","sending")).fetchone():
    sys.exit("Settlement still pending. Check diagnostics.")
copy = sqlite3.connect(":memory:")
source.backup(copy)
if copy.execute("PRAGMA integrity_check").fetchall() != [("ok",)]:
    sys.exit("SQLite integrity check failed")
sys.stdout.buffer.write(copy.serialize())
' > "$backup/bridge.db"
test -s "$backup/bridge.db"
umask 022
for file in Dockerfile requirements.txt bridge.py ledger.py motion.py .dockerignore compose.yaml; do
    unzip -joq "$zip" "stock-bridge/$file" -d .
    chmod 0644 "$file"
done
docker compose config --quiet
docker compose pull stock-bridge
docker compose up -d stock-bridge
docker compose ps stock-bridge
docker compose logs --tail=20 stock-bridge
