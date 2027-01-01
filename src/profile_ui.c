        pspDebugScreenEnableBackColor(0);
        pspDebugScreenSetTextColor(0xFFEDE4D2u);
        pspDebugScreenSetXY(3, 1);  pspDebugScreenPrintf("Create Profile");
        pspDebugScreenSetXY(3, 2);  pspDebugScreenPrintf("Edit your character's appearance.");
        pspDebugScreenSetXY(4, 8);  pspDebugScreenPrintf("Gender:  < %s >", gender ? "Female" : "Male");
        pspDebugScreenSetXY(4, 10); pspDebugScreenPrintf("Class:   < %s >", kClasses[cls]);
        pspDebugScreenSetXY(4, 13); pspDebugScreenPrintf("Edit Appearance");
        pspDebugScreenSetXY(8, 27); pspDebugScreenPrintf("OK");
        int sum = 0;
        for (int s = 0; s < 8; ++s) {
            int val = (int)class_rows[cls][kOffs[s]];
            sum += val;
            pspDebugScreenSetXY(44, 8 + s * 2);
            pspDebugScreenPrintf("%-13s %2d", kStats[s], val);
        }
        int sl = (sum - 79 < 1) ? 1 : (sum - 79);
        pspDebugScreenSetXY(44, 26); pspDebugScreenPrintf("Soul Level    %2d", sl);
        pspDebugScreenSetXY(3, 32);  pspDebugScreenPrintf("D-Pad: Item/Value  X: Select  O: Back  Analog: Rotate");
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
        ++g_frame_idx;
    }
    free_head(&hp);
    return confirmed;
}
