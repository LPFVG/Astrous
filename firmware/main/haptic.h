#pragma once
namespace haptic {
void init();
void tick();
void alarm(int duration_ms = 5000);
void click();
void notice();
void stop();
}  
