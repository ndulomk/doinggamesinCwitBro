#include "raylib.h"
#include "db.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

/* ── Window ──────────────────────────────────────────────────── */
#define SW   800
#define SH   600
#define FPS   60

/* ── Pseudo-3D road constants ────────────────────────────────── */
#define HORIZON_Y     240        /* screen Y of horizon              */
#define NUM_LINES     (SH - HORIZON_Y)  /* one scanline per screen row */
#define CAM_DIST      0.84f      /* camera depth (FOV)               */
#define ROAD_W        2200.0f    /* half road width in world space    */
#define STRIPE_LEN    8          /* alternating color every N lines   */

/* ── Physics ─────────────────────────────────────────────────── */
#define MAX_SPD      280.0f
#define ACCEL        200.0f
#define BRAKE_F      300.0f
#define FRICTION     160.0f
#define STEER_BUILD    3.5f
#define STEER_DAMP     8.0f
#define ROAD_EDGE      0.90f     /* plr_x beyond this = off road      */
#define GRASS_DRAG     0.97f
#define RACE_DIST   6000.0f

/* ── Car sprite layout ───────────────────────────────────────── */
/* car_player.png: 1536x1024, 5 frames horizontal
   Cars sit in top ~40% (roughly y=250..650 of 1024)
   Frame order: 0=left 1=straight 2=straight2 3=accel 4=crash
   We'll treat: 0=left, 1=straight, 2=right, 3=accel, 4=crash   */
#define PLR_NF    5
#define PLR_FW    (1536/5)   /* 307 px per frame                   */
#define PLR_FH    1024
/* crop to just the car — skip bottom whitespace                  */
#define PLR_CROP_Y   180     /* start of car in texture            */
#define PLR_CROP_H   480     /* height of useful car pixels        */
/* drawn size on screen */
#define PLR_DW    200
#define PLR_DH    130

/* ── Opponent ────────────────────────────────────────────────── */
#define OPP_DIST_FAR  1500.0f
#define OPP_DIST_NEAR   20.0f

/* ── Dialogue ────────────────────────────────────────────────── */
#define MAX_CHARS 120
typedef struct { const char *who; const char *txt; Color col; } DLine;
static DLine dial[] = {
    {"Jovani","Irmao... estamos mesmo a saltar de um aviao.",      RAYWHITE},
    {"Kito",  "Calma. Ganhas a corrida, ganhas o carro. Simples.", SKYBLUE },
    {"Jovani","Simples?! Estamos a 3000 metros de altura!",        RAYWHITE},
    {"Marta", "Parem de se queixar. Eu salto primeiro.",            PINK    },
    {"Jovani","Ok. Velocidade Furiosa. Vamos nessa.",              YELLOW  },
};
#define NDIAL 5

typedef struct { float x,y,s,r; } Cloud;
#define NCL 8

typedef enum { S_INTRO, S_DIAL, S_RACE, S_FINISH } GState;

/* ── White-to-alpha helper ───────────────────────────────────── */
static Texture2D load_car(const char *path) {
    Image img = LoadImage(path);
    /* Replace white and near-white background with transparency  */
    int n = img.width * img.height;
    Color *px = LoadImageColors(img);
    for (int i = 0; i < n; i++) {
        int r=px[i].r, g=px[i].g, b=px[i].b;
        /* white background: all channels high and similar        */
        if (r>200 && g>200 && b>200 && abs(r-g)<30 && abs(g-b)<30)
            px[i] = BLANK;
    }
    /* Write back */
    for (int y=0;y<img.height;y++)
        for (int x=0;x<img.width;x++)
            ImageDrawPixel(&img,x,y,px[y*img.width+x]);
    UnloadImageColors(px);
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    return t;
}

/* ═══════════════════════════════════════════════════════════════ */
int main(void) {

    InitWindow(SW, SH, "Velocidade Furiosa");
    SetTargetFPS(FPS);

    if (!db_init("saves/game.db")) { CloseWindow(); return 1; }
    PlayerSave save = {0};
    db_load_player(&save);

    Texture2D tex_plr = load_car("public/car_player.png");
    Texture2D tex_opp = load_car("public/car_opponents.png");

    /* ── Player state ─────────────────────────────────────────── */
    float plr_x    = 0;      /* road-space -1..+1                  */
    float plr_spd  = 0;
    float steer    = 0;
    float cam_pos  = 0;      /* world position (for stripe offset) */
    float race_dist= 0;
    bool  off_road = false;
    bool  crashed  = false;
    float crash_t  = 0;

    /* ── Opponent (Kito, blue) ────────────────────────────────── */
    float opp_dist = 500.0f;  /* world units ahead (+) or behind  */
    float opp_x    = -0.25f;
    float opp_spd  = 170.0f;

    /* ── Intro ────────────────────────────────────────────────── */
    Cloud cl[NCL]={{50,80,.4f,40},{200,140,.6f,28},{420,60,.5f,50},
                   {600,110,.3f,35},{730,70,.7f,22},{100,180,.5f,32},
                   {350,200,.4f,44},{650,160,.6f,30}};
    float px=-160,py=100;
    int   di=0; float dct=0; bool ddone=false;
    float it=0,ta=0,race_t=0,fin_t=0;
    GState gs = S_INTRO;

    /* ═══════════════════════════════════════════════════════════ */
    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        if (dt > 0.05f) dt = 0.05f;

        /* ── UPDATE ───────────────────────────────────────────── */
        if (gs==S_INTRO){
            it+=dt; ta=it<2?it/2:1;
            if(it>=3) gs=S_DIAL;
        }
        if (gs==S_DIAL){
            for(int i=0;i<NCL;i++){cl[i].x-=cl[i].s;if(cl[i].x<-80)cl[i].x=SW+40;}
            px+=110*dt; if(px>SW+160)px=-160;
            py=100+sinf(px*.01f)*8;
            if(di<NDIAL&&!ddone){
                dct+=dt*38;
                int tot=(int)strlen(dial[di].txt);
                if((int)dct>=tot){dct=(float)tot;ddone=true;}
            }
            if(IsKeyPressed(KEY_SPACE)||IsKeyPressed(KEY_ENTER)){
                if(!ddone){dct=(float)strlen(dial[di].txt);ddone=true;}
                else{di++;dct=0;ddone=false;}
            }
            if(di>=NDIAL) gs=S_RACE;
        }
        if (gs==S_RACE){
            race_t+=dt;
            bool up   =IsKeyDown(KEY_W)||IsKeyDown(KEY_UP);
            bool dn   =IsKeyDown(KEY_S)||IsKeyDown(KEY_DOWN);
            bool left =IsKeyDown(KEY_A)||IsKeyDown(KEY_LEFT);
            bool right=IsKeyDown(KEY_D)||IsKeyDown(KEY_RIGHT);

            /* Speed */
            if(up)      plr_spd+=ACCEL*dt;
            else if(dn) plr_spd-=BRAKE_F*dt;
            else {
                float f=FRICTION*dt;
                if(fabsf(plr_spd)<f)plr_spd=0;
                else plr_spd-=(plr_spd>0?f:-f);
            }
            if(plr_spd>MAX_SPD)plr_spd=MAX_SPD;
            if(plr_spd<0)plr_spd=0;

            /* Smooth steer */
            float si=left?-1.f:right?1.f:0.f;
            if(si!=0) steer+=(si-steer)*STEER_BUILD*dt;
            else      steer-=steer*STEER_DAMP*dt;
            if(steer> 1)steer= 1;
            if(steer<-1)steer=-1;

            /* Lateral */
            plr_x+=steer*(plr_spd/MAX_SPD)*3.5f*dt;
            if(plr_x> 1)plr_x= 1;
            if(plr_x<-1)plr_x=-1;

            off_road=fabsf(plr_x)>ROAD_EDGE;
            if(off_road)plr_spd*=GRASS_DRAG;

            if(fabsf(plr_x)>=1.f&&!crashed){
                crashed=true;crash_t=1.0f;plr_spd*=0.2f;
            }
            if(crashed){crash_t-=dt;if(crash_t<=0)crashed=false;}

            /* Advance world position — drives stripe animation   */
            cam_pos  +=plr_spd*dt;
            race_dist+=plr_spd*dt;

            /* Opponent relative movement */
            opp_dist-=(plr_spd-opp_spd)*dt;
            if(opp_dist>OPP_DIST_FAR) opp_dist=OPP_DIST_FAR;
            if(opp_dist<-400)         opp_dist=-400;

            if(race_dist>=RACE_DIST) gs=S_FINISH;
        }
        if(gs==S_FINISH){
            fin_t+=dt;
            plr_spd*=0.97f;
            cam_pos+=plr_spd*dt;
            opp_dist-=(plr_spd-opp_spd)*dt;
        }

        /* ── DRAW ─────────────────────────────────────────────── */
        BeginDrawing();
        ClearBackground(BLACK);

        /* ════ INTRO / DIALOGUE ════ */
        if(gs==S_INTRO||gs==S_DIAL){
            DrawRectangle(0,0,SW,SH/2,(Color){30,120,200,255});
            DrawRectangle(0,SH/2,SW,SH/2,(Color){160,210,240,255});
            DrawRectangle(0,SH-80,SW,80,(Color){60,140,60,255});
            for(int i=0;i<NCL;i++){
                int cx=(int)cl[i].x,cy=(int)cl[i].y;float r=cl[i].r;
                DrawCircle(cx,cy,r,(Color){255,255,255,200});
                DrawCircle(cx+(int)(r*.7f),cy-(int)(r*.3f),r*.7f,(Color){255,255,255,180});
                DrawCircle(cx-(int)(r*.6f),cy-(int)(r*.2f),r*.6f,(Color){255,255,255,180});
            }
            DrawRectangle((int)px,(int)py,130,28,(Color){80,80,90,255});
            DrawRectangle((int)px+10,(int)py-18,100,18,(Color){100,100,110,255});
            DrawRectangle((int)px+25,(int)py+28,60,10,(Color){100,100,110,255});
            if(gs==S_INTRO){
                unsigned char a=(unsigned char)(ta*255);
                DrawText("VELOCIDADE FURIOSA",75,215,54,(Color){255,220,0,a});
                DrawText("Jovani & os amigos",238,282,24,(Color){255,255,255,a});
                DrawText("ESPACO para comecar",270,540,14,(Color){200,200,200,(unsigned char)(a*.8f)});
            }
            if(gs==S_DIAL&&di<NDIAL){
                DrawRectangle(20,SH-160,SW-40,140,(Color){0,0,0,190});
                DrawRectangleLines(20,SH-160,SW-40,140,(Color){255,220,0,220});
                DrawText(dial[di].who,40,SH-148,20,dial[di].col);
                char buf[MAX_CHARS+1];
                int n=(int)dct;if(n>MAX_CHARS)n=MAX_CHARS;
                strncpy(buf,dial[di].txt,(size_t)n);buf[n]='\0';
                DrawText(buf,40,SH-118,18,RAYWHITE);
                if(ddone)DrawText("[ESPACO] continuar",SW-210,SH-36,14,(Color){180,180,180,200});
            }
        }

        /* ════ RACE ════ */
        if(gs==S_RACE||gs==S_FINISH){

            /* ── Sky ──────────────────────────────────────────── */
            DrawRectangle(0,0,SW,HORIZON_Y,(Color){100,170,230,255});
            /* simple cloud row */
            for(int c=0;c<5;c++){
                int cx=80+c*160-(int)(cam_pos*0.02f)%160;
                DrawRectangle(cx,60,80,20,(Color){255,255,255,180});
                DrawRectangle(cx+10,45,60,20,(Color){255,255,255,180});
            }

            /* ── Pseudo-3D road (scanline renderer) ──────────── */
            /* For each screen row below horizon, compute depth z,
               then project road edges and determine color.       */

            /* stripe_offset makes road appear to scroll forward  */
            float stripe_off = cam_pos * 0.3f;

            for (int row = 0; row < NUM_LINES; row++) {
                int screen_y = HORIZON_Y + row;

                /* Depth: how far away is this scanline?
                   Linear from ~infinity at row=0 to 0 at row=NUM_LINES */
                float t    = (float)row / NUM_LINES;  /* 0=horizon 1=near */
                float z    = CAM_DIST / (t + 0.001f); /* perspective depth */

                /* Road half-width in screen pixels at this depth */
                float road_screen_w = ROAD_W / z;

                /* Road centre X — shifts with player steering   */
                float road_cx = SW/2.0f - plr_x * road_screen_w * 0.8f;

                float left_x  = road_cx - road_screen_w;
                float right_x = road_cx + road_screen_w;

                /* Stripe pattern: alternates every STRIPE_LEN rows
                   offset by stripe_off makes it scroll             */
                int stripe = (int)((row + stripe_off)) / STRIPE_LEN;
                int alt    = stripe % 2;

                /* Colors */
                Color col_road  = alt ? (Color){70,70,75,255}
                                      : (Color){55,55,60,255};
                Color col_grass = alt ? (Color){50,168,50,255}
                                      : (Color){38,140,38,255};
                Color col_edge  = alt ? (Color){220,30,30,255}
                                      : (Color){240,240,240,255};

                float edge_w = road_screen_w * 0.06f;
                if(edge_w<2)edge_w=2;

                /* Draw grass (full width) */
                DrawLine(0,         screen_y, (int)left_x,   screen_y, col_grass);
                DrawLine((int)right_x, screen_y, SW,         screen_y, col_grass);

                /* Draw road */
                DrawLine((int)left_x, screen_y, (int)right_x, screen_y, col_road);

                /* Draw edge curbs */
                DrawLine((int)left_x,           screen_y,
                         (int)(left_x+edge_w),  screen_y, col_edge);
                DrawLine((int)(right_x-edge_w),  screen_y,
                         (int)right_x,           screen_y, col_edge);

                /* Centre dashes — every other stripe, narrow     */
                if(alt){
                    float dash_w = road_screen_w*0.04f;
                    if(dash_w>=1){
                        DrawLine((int)(road_cx-dash_w),screen_y,
                                 (int)(road_cx+dash_w),screen_y,
                                 (Color){255,255,255,200});
                    }
                }
            }

            /* ── Opponent ─────────────────────────────────────── */
            if(opp_dist>OPP_DIST_NEAR&&opp_dist<OPP_DIST_FAR){
                /* Map dist to t: far=0 near=1 */
                float t  = 1.0f-(opp_dist/OPP_DIST_FAR);
                float pt = t*t*t;   /* cubic — feels more natural   */

                float oy = HORIZON_Y+(SH-HORIZON_Y-40)*pt;
                float z  = opp_dist/ROAD_W*CAM_DIST*80.0f+0.1f;
                float road_w_at_opp = ROAD_W/z;

                float dx = (opp_x-plr_x)*road_w_at_opp*0.8f;
                float ox = SW/2.0f + dx;

                float ow = PLR_DW*pt;
                float oh = PLR_DH*pt;
                if(ow<6)goto skip_opp;

                {
                    /* Blue car = index 0 in opponents sheet: x=0, w=512 */
                    int ofw=tex_opp.width/3;
                    Rectangle osrc={0,0,(float)ofw,(float)tex_opp.height};
                    Rectangle odst={ox-ow/2,oy-oh,ow,oh};
                    DrawTexturePro(tex_opp,osrc,odst,(Vector2){0,0},0,WHITE);
                    if(pt>0.4f)
                        DrawText("Kito",(int)(ox-16),(int)(oy-oh-14),
                                 (int)(10+6*pt),SKYBLUE);
                }
                skip_opp:;
            }
            if(opp_dist<=0)
                DrawText("KITO ATRAS!",(int)(SW/2-60),(int)(SH-130),
                         16,(Color){255,180,0,210});

            /* ── Player car ───────────────────────────────────── */
            {
                /* Pick frame */
                int frame;
                if(crashed)          frame=4;
                else if(steer<-0.25f) frame=0;   /* lean left  */
                else if(steer> 0.25f) frame=2;   /* lean right */
                else if(plr_spd>MAX_SPD*0.6f) frame=3; /* accel */
                else                  frame=1;

                float pcx = SW/2.0f + steer*22.0f;
                float pcy = (float)(SH - PLR_DH - 10);

                Rectangle psrc={(float)(frame*PLR_FW),(float)PLR_CROP_Y,
                                (float)PLR_FW,(float)PLR_CROP_H};
                Rectangle pdst={pcx-PLR_DW/2.0f,pcy,(float)PLR_DW,(float)PLR_DH};
                DrawTexturePro(tex_plr,psrc,pdst,(Vector2){0,0},0,WHITE);

                /* Grass dust */
                if(off_road&&plr_spd>20){
                    DrawCircle((int)pcx,(int)(pcy+PLR_DH),24,(Color){200,170,90,100});
                    DrawCircle((int)(pcx-22),(int)(pcy+PLR_DH-8),14,(Color){200,170,90,70});
                }
            }

            /* ── Finish line ──────────────────────────────────── */
            {
                float dleft=RACE_DIST-race_dist;
                if(dleft>0&&dleft<700){
                    float t=1.0f-dleft/700.0f;
                    float pt=t*t;
                    float fy=HORIZON_Y+(SH-HORIZON_Y-40)*pt;
                    float z=dleft/ROAD_W*CAM_DIST*80.0f+0.1f;
                    float fw=ROAD_W/z*2.0f;
                    if(fw>SW)fw=SW;
                    float fx=SW/2.0f-fw/2.0f;
                    int nsq=16;
                    float sqw=fw/nsq;
                    float sqh=4+20*pt;
                    for(int s=0;s<nsq;s++)
                        DrawRectangle((int)(fx+s*sqw),(int)(fy-sqh/2),
                                      (int)sqw+1,(int)sqh,
                                      s%2==0?WHITE:BLACK);
                }
            }

            /* ── HUD ──────────────────────────────────────────── */
            int kmh=(int)(plr_spd*3.6f*0.5f);
            DrawRectangle(14,SH-66,164,52,(Color){0,0,0,160});
            DrawText(TextFormat("%3d km/h",kmh),20,SH-60,22,RAYWHITE);
            DrawRectangle(20,SH-28,148,10,(Color){40,40,40,200});
            DrawRectangle(20,SH-28,(int)(plr_spd/MAX_SPD*148),10,
                          off_road?(Color){220,140,40,230}:(Color){50,230,80,230});

            float prog=race_dist/RACE_DIST;if(prog>1)prog=1;
            DrawRectangle(SW/2-150,10,300,12,(Color){0,0,0,160});
            DrawRectangle(SW/2-150,10,(int)(prog*300),12,(Color){255,220,0,230});
            DrawText("META",SW/2+155,8,13,(Color){255,220,0,200});

            int pos=(opp_dist>0)?2:1;
            DrawText(TextFormat("%d/2",pos),SW-68,12,30,YELLOW);
            DrawText(TextFormat("%.1fs",race_t),20,14,15,(Color){200,200,200,160});

            if(off_road)
                DrawText("FORA DA PISTA!",SW/2-95,70,24,(Color){255,70,70,230});
            if(crashed)
                DrawText("CRASH!",SW/2-48,104,28,(Color){255,100,0,230});

            DrawText("W/S acelerar   A/D dirigir",
                     SW/2-112,SH-18,13,(Color){150,150,150,120});
        }

        /* ════ FINISH ════ */
        if(gs==S_FINISH){
            DrawRectangle(0,0,SW,SH,(Color){0,0,0,170});
            int won=(opp_dist<0);
            DrawText(won?"GANHASTES!":"PERDESTE...",
                     SW/2-140,160,60,won?YELLOW:RED);
            DrawText(TextFormat("Tempo: %.1fs",race_t),SW/2-100,250,26,RAYWHITE);
            if(won)DrawText("O carro do Kito e teu!",SW/2-130,290,22,SKYBLUE);
            DrawText(TextFormat("[ %s ]",save.name),SW/2-50,330,18,(Color){200,200,200,180});
            if(fin_t>1.5f)
                DrawText("[ESPACO] jogar novamente",SW/2-140,400,22,(Color){200,200,200,200});
            if(IsKeyPressed(KEY_SPACE)&&fin_t>1.5f){
                plr_x=0;plr_spd=0;steer=0;cam_pos=0;
                race_dist=0;race_t=0;fin_t=0;
                off_road=false;crashed=false;
                opp_dist=500;
                gs=S_RACE;
            }
        }

        DrawFPS(SW-55,SH-20);
        EndDrawing();
    }

    UnloadTexture(tex_plr);
    UnloadTexture(tex_opp);
    db_close();
    CloseWindow();
    return 0;
}