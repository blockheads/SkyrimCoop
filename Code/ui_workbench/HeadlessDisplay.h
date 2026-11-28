#pragma once

struct HeadlessDisplay
{
    ~HeadlessDisplay();
    bool Start();

#ifndef _WIN32
  private:
    int m_process = -1; // Xvfb
#endif
};
