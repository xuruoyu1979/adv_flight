#pragma once
#include "kit.h"

struct Heard {
    int shot=0, foeShot=0, hit=0, hurt=0, blast=0, splash=0, launch=0, inbound=0, lock=0, evade=0;
    int down=0, wave=0, clear=0, win=0, lose=0, morph=0, roll=0, empty=0, reload=0, restart=0;
};

struct Feel {
    float shake=0, flash=0, slow=0;
    float x=0, y=0;
    int noteId=0, noteN=0;
    float noteAge=99;
    void note(int id, int n) { noteId=id; noteN=n; noteAge=0; }
};

struct Craft {
    float x=0, y=0, z=58;
    float yaw=0.9f, yawRate=0;
    float roll=0, pitch=0;
    float spin=-1, spinDir=1;
    float vx=0, vy=0, vz=0;
};
