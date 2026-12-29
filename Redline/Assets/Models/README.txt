XiRo: Redline - Tripo 3D models

Put Xi's Tripo models here (in the repo) to build them into the game, or put them in the game's
LocalState\Models folder on a PC or Xbox to try them without a new build. The game's
"Tripo models" screen shows which ones loaded and where the folder is.

  car.glb     Redline GT street car
  bike.glb    XiRo's dirt bike
  hover.glb   XiRo hover racer
  rider.glb   XiRo seated, for the car's cockpit (optional; the built-in XiRo is used otherwise)

Format: GLB (glTF binary), with textures inside it (PNG or JPEG, up to 2048 x 2048 is plenty).
Export without Draco or meshopt compression. One model per file, no animation needed.
The front of the vehicle should face +Z; if it doesn't, set a turn in models.txt.
Size doesn't matter: the game scales each model to its vehicle. Keep it under about
300,000 triangles so it runs smoothly on a Series S.
