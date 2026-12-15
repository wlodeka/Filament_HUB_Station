from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
writer = (ROOT / 'src/services/tag_write.cpp').read_text(encoding='utf-8')
scale = (ROOT / 'src/hardware/scale_state.cpp').read_text(encoding='utf-8')
ndef = writer[writer.index('#define NDEF_JSON_MAX'):]
ndef = ndef[:ndef.index('\n}\n', ndef.index('static bool writeNdefJson')) + 3]
weigh = scale[scale.index('bool scaleCanWriteSpool'):scale.index('\n#endif', scale.index('bool scaleCanWriteSpool'))]
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
static uint8_t tag[128][4];
static int corruptPage;
constexpr int TW_ERR_WRITE = 1, TW_ERR_SPACE = 2, NTAG_FIRST_USER_PAGE = 4;
uint8_t lastUserPage() { return 127; }
uint16_t tagUserBytes() { return 496; }
void progressBegin(uint16_t) {}
bool wrPage(uint8_t page, const uint8_t* data) {
  memcpy(tag[page], data, 4);
  if (page == corruptPage) ++tag[page][2];
  return true;
}
bool rdPageIs(uint8_t page, const uint8_t* data) { return !memcmp(tag[page], data, 4); }
bool scaleHasCalibratedReading() { return true; }
bool currentScaleTag() { return false; }
bool held = true;
bool scaleRetainsSpool() { return held; }
bool lookupPending() { return false; }
bool sm_found = true;
int sm_id = 57, sm_dup_count = 1;
'''
checks = r'''
int main() {
  const char* payload = "{\"protocol\":\"openspool\",\"type\":\"PLA\",\"brand\":\"Tecbears\"}";
  assert(writeNdefJson(payload) && tag[4][0] == 3 && tag[4][1] > 0);
  assert(!memcmp(reinterpret_cast<const uint8_t*>(tag) + 37, payload, strlen(payload)));
  corruptPage = 10;
  assert(!writeNdefJson(payload));
  assert(scaleCanWriteSpool(57) && !scaleCanWriteSpool(56));
  held = false;
  assert(!scaleCanWriteSpool(57));
}
'''
with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    source = work / 'regression.cpp'
    target = work / ('regression.exe' if os.name == 'nt' else 'regression')
    source.write_text(fixture + ndef + weigh + checks, encoding='utf-8')
    args = ['cl', '/nologo', '/EHsc', str(source), '/Fe:' + str(target)] if os.name == 'nt' else [
        os.environ.get('CXX', 'c++'), str(source), '-o', str(target)]
    subprocess.run(args, cwd=work, check=True)
    subprocess.run([str(target)], cwd=work, check=True)
    print('PASS NDEF whole-record readback and weight eligibility through NFC dropouts')
