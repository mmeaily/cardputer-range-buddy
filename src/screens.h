#pragma once
#include "ui.h"

Screen* homeScreen();
Screen* timerScreen();
Screen* ballisticsScreen();
Screen* levelScreen();
Screen* settingsScreen();
Screen* timerSettingsScreen();

// Current IMU pitch (deg, along the long edge, nose-up positive) and roll, offsets applied.
void imuAngles(float& pitchDeg, float& rollDeg);
