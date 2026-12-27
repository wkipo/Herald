#include "FT6236.h"

int readTouchReg(int reg) {
  Wire.beginTransmission(TOUCH_I2C_ADD);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom(TOUCH_I2C_ADD, 1) != 1) return -1;
  return Wire.read();
}

void ft6236_pos(int pos[2]) {
  // Coordinates/event bits can remain stale after release. TD_STATUS is the
  // authority for whether a finger is present. Read it and the first point
  // together so bytes do not come from separate touch reports.
  pos[0] = -1;
  pos[1] = -1;
  Wire.beginTransmission(TOUCH_I2C_ADD);
  Wire.write(TOUCH_REG_STATUS);
  if (Wire.endTransmission(false) != 0) return;
  if (Wire.requestFrom(TOUCH_I2C_ADD, 5) != 5) return;

  uint8_t count = Wire.read() & 0x0f;
  uint8_t xh = Wire.read();
  uint8_t xl = Wire.read();
  uint8_t yh = Wire.read();
  uint8_t yl = Wire.read();
  uint8_t event = xh >> 6;
  if (count < 1 || count > 2 || event == 1 || event == 3) return;

  pos[0] = ((xh & 0x0f) << 8) | xl;
  pos[1] = ((yh & 0x0f) << 8) | yl;
}

int getTouchPointX() {
  int pos[2];
  ft6236_pos(pos);
  return pos[0];
}

int getTouchPointY() {
  int pos[2];
  ft6236_pos(pos);
  return pos[1];
}
