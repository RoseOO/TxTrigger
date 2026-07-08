// Web server providing status and manual relay control
#pragma once

void webServerInit();
void webServerStart();

// Log a HID command for display on the web debug page
void webServerLogHidCommand(const char* cmd);
void webServerLogRemoteResponse(const char* resp);
