// Web server providing relay status and manual control
#pragma once

void webServerInit();
void webServerStart();
void webLog(const char* tag, const char* msg);
