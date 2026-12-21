# GEngine 4.2.0 Sound Lab (音效创作编辑器)
#
# SoundSynth: pure procedural synthesis (waveforms / ADSR / sequencer / WAV /
# .gesfx project JSON / AudioSystem preview) compiled into ge_audio.
# AudioEditor: Dear ImGui workspace (Workspace::AudioLab = 8) compiled into ge_editor.
# The test TU tests/unit/TestSoundSynth.cpp is auto-globbed into GEEditor.

target_sources(ge_audio PRIVATE
  ${CMAKE_SOURCE_DIR}/src/audio/SoundSynth.cpp
)

target_sources(ge_editor PRIVATE
  ${CMAKE_SOURCE_DIR}/src/editor/audio_editor/AudioEditor.cpp
)
