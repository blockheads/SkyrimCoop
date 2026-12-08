#pragma once

struct HeadlessDisplay
{
    HeadlessDisplay() = default;
    ~HeadlessDisplay();
    HeadlessDisplay(const HeadlessDisplay&) = delete;
    HeadlessDisplay& operator=(const HeadlessDisplay&) = delete;
    HeadlessDisplay(HeadlessDisplay&&) = delete;
    HeadlessDisplay& operator=(HeadlessDisplay&&) = delete;
    bool Start();

#ifndef _WIN32
  private:
    int m_process = -1; // Xvfb
#endif
};
