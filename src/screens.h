#pragma once
#include "ui.h"

Screen* homeScreen();
Screen* timerScreen();
Screen* ballisticsScreen();
Screen* levelScreen();
Screen* settingsScreen();
Screen* timerSettingsScreen();
Screen* drillsScreen();
Screen* dryFireScreen();
Screen* companionScreen();
Screen* drillTimerScreen(int drillIndex);

// Current IMU pitch (deg, along the long edge, nose-up positive) and roll, offsets applied.
void imuAngles(float& pitchDeg, float& rollDeg);
