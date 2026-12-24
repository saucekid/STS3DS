// Sound effects: the game's SoundMaster keys, played on the DSP (ndsp). The packer converts each key's file from the
// user's audio/sound folder to 16-bit mono PCM (romfs:/sfx/<KEY>.pcm); they load on first use and stay resident.
// Without the DSP firmware (sdmc:/3ds/dspfirm.cdc on hardware) ndspInit fails and every call is a no-op.
#pragma once

namespace sfx {

bool init();
void exit();
// SoundMaster.play(key): volume SOUND_VOLUME * MASTER_VOLUME (0.5 * 0.5 by default) times vol; pitch 1 = as recorded.
void play(const char* key, float vol = 1, float pitch = 1);
// SoundMaster.play(key, pitchVariation): pitch 1 +- a random amount up to var.
void playVar(const char* key, float var);
// SoundMaster.play(key, true): at the music's volume (DEATH_STINGER).
void playMusicVol(const char* key);
// SoundMaster.stop(key): every channel playing it.
void stop(const char* key);
// SoundMaster.playAndLoop(key): one looping sound at a time on its own channel (the rest room's fire);
// loopVolume scales it (for fadeOut), stopLoop ends it.
void loop(const char* key, float vol = 1);
void loopVolume(float vol);
void stopLoop();
void loopFadeOut();           // SoundMaster.fadeOut (SoundInfo): 5 s on Interpolation.fade, then it stops; another loop() replaces it
// Settings: SOUND_VOLUME * MASTER_VOLUME (the options panel's sliders); the loop follows at once.
void setGain(float g);
void setMusicGain(float g);   // MUSIC_VOLUME * MASTER_VOLUME, for playMusicVol
// The scene's ambiance (AbstractScene.fadeInAmbiance / fadeOutAmbiance): a long loop streamed from romfs in small
// pieces on its own channel, so the 45 s tracks never sit in linear memory. ambience(key) starts it unless that key
// is already playing (a fading one comes back up); ambienceFadeOut fades it over SoundInfo's 5 s, then stops it.
void ambience(const char* key);
void ambienceFadeOut();
void ambienceStop();
void purge();                    // small memory: every sound that is not playing goes
void update();                // once a frame: keeps the loop's pieces queued

} // namespace sfx
