#pragma once
#include <Arduino.h>

// Passwords use their UTF-8 bytes. Output must be a separate String.
bool encryptBackup(const String &plain, const String &password, String &output);
bool decryptBackup(const String &input, const String &password, String &plain);
