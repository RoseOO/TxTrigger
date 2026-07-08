# TinyUSB HID Framework Patch
#
# Required for dcttech protocol Feature reports without a Report ID.
# Without this, TinyUSB's parser skips report_id=0, causing all
# Feature reports (HidD_SetFeature/HidD_GetFeature) to be silently dropped.
#
# File to patch:
#   ~/.platformio/packages/framework-arduinoespressif32/libraries/USB/src/USBHID.cpp
#
# Line ~127-129, change:
#
#   if(!report_id){
#       //todo: handle better when device has no report ID set
#       break;
#
# To:
#
#   if(!report_id){
#       // Add report_id=0 to lookup so Feature reports work without a Report ID
#       device->report_ids[r] = report_id;
#       break;
#
# Rebuild after applying.

--- a/libraries/USB/src/USBHID.cpp
+++ b/libraries/USB/src/USBHID.cpp
@@ -127,8 +127,8 @@
                     if(hid_report_map->reports[i].protocol_mode == ESP_HID_PROTOCOL_MODE_REPORT){
                         report_id = hid_report_map->reports[i].report_id;
                         for(uint8_t r=0; r<device->reports_num; r++){
                             if(!report_id){
-                                //todo: handle better when device has no report ID set
+                                // Add report_id=0 to lookup so Feature reports work without a Report ID
+                                device->report_ids[r] = report_id;
                                 break;
                             } else if(report_id == device->report_ids[r]){
