#pragma once

// Starts the password-protected Arduino OTA service on the current Wi-Fi
// interface. Wi-Fi must already be running before this is called.
void beginOtaUpdate();

// Call frequently from loop() so wireless uploads can make progress.
void handleOtaUpdate();
