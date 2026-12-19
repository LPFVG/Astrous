#pragma once
namespace ble_mouse {
void init();
void stop();
bool connected();
bool advertising();
void move(int dx, int dy, int wheel = 0);
void click(int button);
void low_power(bool on);
}  
