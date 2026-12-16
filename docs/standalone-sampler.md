# Standalone Studio Sampler preview

This app opens directly into the shared sampler editor. It does not start a
Studio project, record audio input, or require Studio to be running.

1. Import WAV or AIFF files into Mapping, preview the automatic assignment, and
   accept it. Use the mapping selection box to adjust multiple zones together.
2. Audition from the on-screen keyboard or select a hardware MIDI input at the
   top. Notes, velocity, sustain and other incoming MIDI use the native sampler.
3. Choose **Save to Studio**. The suggested location is Studio's **Imported
   Instruments** folder, and the file is a standard `.studiosampler` preset.
   In Studio's instrument browser, open **Import Library** and close it again
   if the existing catalog needs a refresh; search for the instrument name
   in Native Studio. The standalone app can be closed before loading the preset.

Save does not copy the source recordings. Keep them in place on a mounted disk.
Choose a new name to preserve an existing instrument. No live connection,
sample upload, or audio plug-in is involved.

The Intel bundle uses the shared Studio executable with a separate executable
name, bundle ID, and settings. The project document type remains with Studio.
The round-trip regression authors a fixture in the standalone surface, then
loads the file after the surface closes and checks recordings, velocity,
loop points and gain with Studio's native preset reader. Physical audio/MIDI
device acceptance remains a Mac test.
