#pragma once
// MusicMaster: a main track (the act's BGM) and temp tracks (shop, elite, boss) over it, each fading as MainMusic /
// TempMusic do. Streamed from romfs:/music/<file>.ogg (Tremor) on a background thread, two ndsp channels per track.

namespace music {

bool init();
void exit();
void setGain(float g);   // Settings: MUSIC_VOLUME * MASTER_VOLUME (0.5 * 0.5 by default)
void update(float dt);   // once a frame: the fades (MainMusic.update / TempMusic.update)

// MainMusic: file is the ogg's name without the extension ("STS_Level1_NewMix_v1"); fades in over 4 s
void changeBGM(const char* file);
void fadeOutBGM();             // 4 s, then gone
void silenceBGM();             // to 0 over 4 s, still playing
void silenceBGMInstantly();    // 0.25 s
void unsilenceBGM();           // back over 4 s
// TempMusic keys: SHOP, SHRINE, ELITE, BOSS_BOTTOM ... or a file name; the main track is silenced under it
void playTempBGM(const char* key);                            // fades in over 4 s
void playTempBgmInstantly(const char* key, bool loop = true); // 0.25 s
void fadeOutTempBGM();         // the temp tracks fade out over 4 s, the main track comes back
void justFadeOutTempBGM();     // the same, the main track left as it is
void silenceTempBgmInstantly();
void dispose();                // every track stopped at once (the death screen)
void precacheTempBgm(const char* key);   // loaded, silent until playPrecachedTempBgm (0.25 s in)
void playPrecachedTempBgm();

} // namespace music
