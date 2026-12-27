"""Compile the real touch driver/wake code against a fake I2C controller."""
import pathlib
import shutil
import subprocess
import tempfile
import unittest
from test_background_io import function, SOURCE


class TouchInputTests(unittest.TestCase):
    def test_release_and_deferred_wake(self):
        source = SOURCE.read_text()
        callback = function(source, "my_touchpad_read")
        self.assertNotIn("lv_disp_load_scr", callback)
        wire = r'''
#pragma once
#include <cstdint>
#include <vector>
struct FakeWire {
  std::vector<int> packet;
  unsigned index = 0;
  int error = 0, selectedRegister = -1;
  void beginTransmission(int) { index = 0; }
  void write(int reg) { selectedRegister = reg; }
  int endTransmission(bool) { return error; }
  int requestFrom(int, int) { return packet.size(); }
  int read() { return index < packet.size() ? packet[index++] : -1; }
};
extern FakeWire Wire;
'''
        harness = r'''
#include <cassert>
#include <cstddef>
#include <cstdlib>
#include "FT6236.h"
FakeWire Wire;
struct lv_indev_drv_t {};
struct lv_indev_t {};
struct lv_indev_data_t { int state; struct { int x, y; } point; };
const int LV_INDEV_STATE_REL = 0, LV_INDEV_STATE_PR = 1;
const int screenWidth = 480, screenHeight = 320, LCD_BL = 46;
unsigned long lastTouchUpdate = 0;
bool provisioningMode = false, needsSetup = false, screensaverActive = true;
bool wakePending = false, suppressWakeTouch = false, hasUpdated = true;
bool touchHeld = false;
bool otaUiActive() { return false; }
bool dimOverlayActive = false, waitRelease = false;
int8_t pendingRoomStep = 0;
struct { int room_count; } appCfg = {3};
int roomUpdates = 0;
void updateRoomDisplay(int) { ++roomUpdates; }
void lv_indev_wait_release(lv_indev_t *) { waitRelease = true; }
int screenBrightness = 70, currentRoom = 1, screenLoads = 0, resets = 0;
int screen1, screensaver;
int *ui_Screen1 = &screen1, *ui_ScreensaverScreen = &screensaver;
int *active = &screensaver;
lv_indev_t device;
lv_indev_t *touchInput = &device;
unsigned long millis() { return 1234; }
int *lv_scr_act() { return active; }
void lv_disp_load_scr(int *screen) { active = screen; ++screenLoads; }
void lv_indev_reset(lv_indev_t *, void *) { ++resets; }
void ledcWrite(int, int) {}
'''+callback+'\n'+function(source, "handlePendingWake")+'\n'+function(source, "handleRoomNavigation")+r'''
void touch(int x, int y) {
  int rawY = screenWidth - 1 - x;
  Wire.packet = {1, y >> 8, y & 255, rawY >> 8, rawY & 255};
  lv_indev_data_t data = {};
  my_touchpad_read(nullptr, &data);
  assert(data.state == LV_INDEV_STATE_PR);
}
void release(bool expectCancelled) {
  Wire.packet = {0, 0, 0, 0, 0};
  lv_indev_data_t data = {};
  my_touchpad_read(nullptr, &data);
  assert(data.state == LV_INDEV_STATE_REL && waitRelease == expectCancelled);
  waitRelease = false;
  handleRoomNavigation();
}
void frame(int count, int event = 0) {
  Wire.packet = {count, event << 6, 28, 1, 54}; // x=28, y=310
  Wire.error = 0;
}
int main() {
  int pos[2];
  frame(1); ft6236_pos(pos);
  assert(Wire.selectedRegister == 0x02 && pos[0] == 28 && pos[1] == 310);
  frame(0, 2); ft6236_pos(pos);
  assert(pos[0] == -1 && pos[1] == -1); // stale CONTACT coordinates after release
  frame(1, 1); ft6236_pos(pos); assert(pos[0] == -1); // lift-up
  frame(1, 3); ft6236_pos(pos); assert(pos[0] == -1); // invalid event
  frame(3); ft6236_pos(pos); assert(pos[0] == -1); // invalid touch count
  frame(2, 2); ft6236_pos(pos); assert(pos[0] == 28); // first of two fingers
  Wire.error = 1; ft6236_pos(pos); assert(pos[0] == -1);
  Wire.error = 0; Wire.packet = {1, 0}; ft6236_pos(pos); assert(pos[0] == -1);

  lv_indev_data_t data = {};
  frame(1); my_touchpad_read(nullptr, &data);
  assert(wakePending && suppressWakeTouch && data.state == LV_INDEV_STATE_REL);
  assert(active == ui_ScreensaverScreen && screenLoads == 0);
  handlePendingWake();
  assert(active == ui_Screen1 && !screensaverActive && !wakePending);
  assert(screenBrightness == 255 && currentRoom == 1 && resets == 1);
  assert(!hasUpdated && lastTouchUpdate == 1234);
  frame(1, 2); my_touchpad_read(nullptr, &data);
  assert(suppressWakeTouch && data.state == LV_INDEV_STATE_REL); // still held
  frame(0, 2); my_touchpad_read(nullptr, &data);
  assert(!suppressWakeTouch && data.state == LV_INDEV_STATE_REL);
  frame(1); my_touchpad_read(nullptr, &data);
  assert(data.state == LV_INDEV_STATE_PR && data.point.x == 169 && data.point.y == 28);
  assert(screenLoads == 1); // subsequent tap works without another screen load
  release(false);
  Wire.packet = {1, 0, 0, 0, 0}; my_touchpad_read(nullptr, &data);
  assert(data.state == LV_INDEV_STATE_PR); // valid edge touch is not rejected
  release(false);

  currentRoom = 0;
  touch(40, 100); touch(45, 106); release(false); // tap with jitter
  touch(40, 100); touch(65, 101); release(true); // short drag
  touch(40, 100); touch(100, 220); release(true); // mostly vertical
  assert(roomUpdates == 0);
  touch(40, 100); touch(94, 103); touch(400, 108);
  handleRoomNavigation();
  assert(waitRelease && roomUpdates == 0);
  release(true);
  assert(currentRoom == 2 && roomUpdates == 1);
  touch(420, 260); touch(360, 250); release(true);
  assert(currentRoom == 0 && roomUpdates == 2);
  dimOverlayActive = true;
  touch(130, 170); touch(320, 170); release(false);
  dimOverlayActive = false;
  appCfg.room_count = 1;
  touch(60, 110); touch(210, 115); release(true);
  assert(currentRoom == 0 && roomUpdates == 2);
}
'''
        with tempfile.TemporaryDirectory(prefix="herald-touch-test-") as directory:
            directory = pathlib.Path(directory)
            (directory / "Wire.h").write_text(wire)
            (directory / "test.cpp").write_text(harness)
            compiler = shutil.which("c++")
            self.assertIsNotNone(compiler)
            subprocess.run([compiler, "-std=c++11", "-I"+str(directory),
                            "-I"+str(SOURCE.parent), str(directory / "test.cpp"),
                            str(SOURCE.parent / "FT6236.cpp"), "-o", str(directory / "test")], check=True)
            subprocess.run([str(directory / "test")], check=True)
