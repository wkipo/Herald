"""Host regression checks for the firmware's actual mailbox/apply functions.
Run: python3 -m unittest discover -s tests -v
Requires a host C++ compiler; hardware/network behavior needs a device check.
"""
import pathlib
import shutil
import subprocess
import tempfile
import unittest

SOURCE = pathlib.Path(__file__).resolve().parents[1] / "Herald.ino"


def function(source, name):
    start = source.index(name + "(")
    start = source.rfind("\n", 0, start) + 1
    opening = source.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


class BackgroundIOTests(unittest.TestCase):
    def test_http_and_lvgl_stay_on_their_own_tasks(self):
        source = SOURCE.read_text()
        worker = function(source, "haWorkerTask")
        for line in source.splitlines():
            if "ha_get_" in line or "ha_fetch_" in line:
                self.assertIn(line, worker)
        self.assertNotIn("lv_", worker)
        self.assertNotIn("lv_", function(source, "drainHaWrites"))
        self.assertIn("getLocalTime(&timeinfo, 0)", source)

    def test_results_and_request_coalescing(self):
        source = SOURCE.read_text()
        structs = source[source.index("struct HaReadRequest {"):source.index("static QueueHandle_t haQueue")]
        harness = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#define MAX_ENTITIES 8
#define pdTRUE 1
'''+structs+r'''
struct Mailbox { unsigned char bytes[512]; bool ready; size_t size; };
Mailbox reads{{}, false, sizeof(HaReadRequest)}, results{{}, false, sizeof(HaReadResult)};
Mailbox *haReadQueue = &reads, *haResultQueue = &results;
int xQueueReceive(Mailbox *q, void *out, int wait) {
  assert(wait == 0);
  if (!q->ready) return 0;
  memcpy(out, q->bytes, q->size); q->ready = false; return pdTRUE;
}
void xQueueOverwrite(Mailbox *q, const void *value) {
  memcpy(q->bytes, value, q->size); q->ready = true;
}
struct { uint8_t room_count = 2, local_room = 0; } appCfg;
uint32_t haRevision = 7;
uint8_t currentRoom = 0, displayed_entity_count = 2;
bool pendingTempActive = false, pendingBrightnessActive = false, setpointKnown = false;
float currentSetpoint = 16;
std::string labels[5];
int ui_ssTemp = 0, ui_ssHumidity = 1, ui_measuredTemp = 2, ui_setTemp = 3, ui_humidity = 4;
bool checked[2] = {false, true};
uint8_t lightBrightness[2][MAX_ENTITIES] = {};
void lv_label_set_text(int obj, const char *text) { labels[obj] = text; }
void syncPresets(float) {}
void syncEntityCheckedState(uint8_t index, bool on) { checked[index] = on; }
'''+function(source, "requestHaRead")+'\n'+function(source, "applyHaResults")+r'''
int main() {
  requestHaRead(0, false);
  requestHaRead(1, true);
  HaReadRequest request;
  assert(xQueueReceive(&reads, &request, 0));
  assert(request.room == 1 && request.sensorsOnly && request.revision == 7);
  pendingTempActive = true;
  requestHaRead(0, false); assert(!reads.ready);
  pendingTempActive = false;
  pendingBrightnessActive = true;
  requestHaRead(0, false); assert(!reads.ready);
  pendingBrightnessActive = false;
  requestHaRead(2, false); assert(!reads.ready);

  HaReadResult result = {};
  result.request = {0, false, 7}; result.setpoint = 22;
  strcpy(result.temperature, "21.5"); strcpy(result.humidity, "45");
  result.entityValid[0] = true; result.entityOn[0] = true;
  result.brightness[0] = 128;
  xQueueOverwrite(&results, &result); applyHaResults();
  assert(lightBrightness[0][0] == 128);
  assert(currentSetpoint == 22 && setpointKnown && checked[0]);
  assert(checked[1]); // missing/failed read must not turn an entity off
  assert(labels[0] == labels[2] && labels[1] == "45%" && labels[4] == "45%");

  ++haRevision; // result fetched before user interaction must be ignored
  result.setpoint = 16; result.entityOn[0] = false;
  xQueueOverwrite(&results, &result); applyHaResults();
  assert(currentSetpoint == 22 && checked[0]);

  result.request.revision = haRevision;
  result.request.room = 1; // another room must not overwrite this screen
  xQueueOverwrite(&results, &result); applyHaResults();
  assert(currentSetpoint == 22 && checked[0]);

  result.request.room = 0; result.request.sensorsOnly = true;
  strcpy(result.humidity, "50");
  xQueueOverwrite(&results, &result); applyHaResults();
  assert(labels[1] == "50%" && labels[4] == "45%" && currentSetpoint == 22 && checked[0]);

  result.request.sensorsOnly = false; pendingTempActive = true;
  xQueueOverwrite(&results, &result); applyHaResults();
  assert(currentSetpoint == 22); // unsent user edit wins over polling
  pendingTempActive = false; result.setpoint = -1;
  xQueueOverwrite(&results, &result); applyHaResults();
  assert(currentSetpoint == 22); // failed thermostat read preserves value
}
'''
        compiler = shutil.which("c++")
        self.assertIsNotNone(compiler, "Host C++ compiler required")
        with tempfile.TemporaryDirectory(prefix="herald-test-") as directory:
            cpp = pathlib.Path(directory) / "test.cpp"
            binary = pathlib.Path(directory) / "test"
            cpp.write_text(harness)
            subprocess.run([compiler, "-std=c++11", str(cpp), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    unittest.main()
