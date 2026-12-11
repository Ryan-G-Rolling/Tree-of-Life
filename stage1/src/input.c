/* Member C: inverse of the exact letterbox transform used by ui_render. */
#include "ui_internal.h"
#include <math.h>
Vector2 input_mouse(void)
{
    float scale=fminf((float)GetScreenWidth()/UI_W,(float)GetScreenHeight()/UI_H);
    Vector2 m=GetMousePosition();
    m.x=(m.x-(GetScreenWidth()-UI_W*scale)/2)/scale;
    m.y=(m.y-(GetScreenHeight()-UI_H*scale)/2)/scale;
    return m;
}
int input_clicked(void)
{
    if(!IsMouseButtonPressed(MOUSE_BUTTON_LEFT))return -1;
    Vector2 m=input_mouse();
    for(int i=g_ui.count-1;i>=0;--i)
        if(g_ui.buttons[i].enabled&&CheckCollisionPointRec(m,g_ui.buttons[i].rect))return i;
    return -1;
}
