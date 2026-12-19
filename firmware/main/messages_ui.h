#pragma once
namespace messages_ui {
void init(void (*wake)());
void post(const char *app,const char *sender,const char *text,const char *time,
          int ongoingId=0,bool refresh=false);
void tick();
void open();
int unread();
}
