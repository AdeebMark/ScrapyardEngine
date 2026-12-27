#pragma once
/* settings.ini beside the exe, one NAME=value a line: puts one line in, every other one as it is. false = it could not be written.
 * tm_setting_drop takes the line out. */
bool tm_setting_keep(const char* name, const char* value);
bool tm_setting_drop(const char* name);
