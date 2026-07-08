// Web server providing status and manual relay control
#pragma once

void webServerInit();
void webServerStart();

void webServerLogHidCommand(const char* cmd);
void webServerLogRemoteResponse(const char* resp);
