/* Member C: same palette and logical canvas as the complete version. */
#include "ui_internal.h"
#include <string.h>
const Color COL_BG = {7,11,22,255};
const Color COL_PANEL = {11,17,32,255};
const Color COL_LINE = {33,49,78,255};
const Color COL_TEXT = {238,246,255,255};
const Color COL_DIM = {170,192,218,255};
const Color COL_ACCENT = {255,197,102,255};
const Color COL_ATP = {255,208,112,255};
const Color COL_BIOMASS = {126,232,152,255};
const Color COL_DNA = {198,162,255,255};
const Color COL_TEAL = {96,224,214,255};
const Color COL_BAD = {255,112,112,255};

void ui_text(const char *s,float x,float y,float size,Color color)
{
    DrawTextEx(g_ui.font,s,(Vector2){x,y},size,1,color);
}

void ui_wrap(const char *s,float x,float y,float width,float size,Color color)
{
    char line[256];
    int length=0;
    float used=0;
    for (int pos=0;s[pos];) {
        int n=0;
        (void)GetCodepointNext(s+pos,&n);
        if(n<1)n=1;
        char cp[8]={0};
        memcpy(cp,s+pos,(size_t)n);
        float advance=MeasureTextEx(g_ui.font,cp,size,1).x;
        if(s[pos]=='\n'||used+advance>width||length+n>=250) {
            line[length]='\0';ui_text(line,x,y,size,color);
            y+=size+8;length=0;used=0;
            if(s[pos]=='\n'){pos+=n;continue;}
        }
        memcpy(line+length,s+pos,(size_t)n);length+=n;used+=advance;pos+=n;
    }
    line[length]='\0';ui_text(line,x,y,size,color);
}

void ui_panel(Rectangle r)
{
    DrawRectangleRec(r,COL_PANEL);
    DrawRectangleLinesEx(r,1,COL_LINE);
}

void ui_button(Rectangle r,int kind,int id,bool enabled,const char *label)
{
    if(g_ui.count>=24)return;
    g_ui.buttons[g_ui.count++]=(UiButton){r,kind,id,enabled,label};
    bool hover=CheckCollisionPointRec(input_mouse(),r);
    Color fill=enabled?(hover?(Color){27,41,68,255}:(Color){18,27,47,255})
                      :(Color){8,12,23,255};
    DrawRectangleRec(r,fill);
    DrawRectangleLinesEx(r,1,enabled&&hover?COL_ACCENT:COL_LINE);
    float w=MeasureTextEx(g_ui.font,label,18,1).x;
    ui_text(label,r.x+(r.width-w)/2,r.y+(r.height-18)/2,18,
            enabled?COL_TEXT:(Color){92,111,139,255});
}
