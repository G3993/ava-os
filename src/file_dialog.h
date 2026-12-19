// native "choose a folder" dialog; returns "" when cancelled or unavailable
#pragma once
#include <string>
std::string pickFolderDialog(const char* title);
// native "choose an audio file" dialog; "" when cancelled or unavailable
std::string pickAudioFileDialog(const char* title);
// native "choose a video file" dialog; "" when cancelled or unavailable
std::string pickVideoFileDialog(const char* title);
