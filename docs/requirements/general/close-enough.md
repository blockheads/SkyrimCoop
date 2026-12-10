# Close enough

One of the general rules: it holds for every feature and is written once, here.

## Requirements

- **R1. Alike is within a few units,** 5 at most. Places, poses and bodies do not have to be exact.
- **R2. Smoothly.** What moves is seen moving a little further with every frame of the game showing it, never held
  and then jumped, whatever the two games' frame rates.
- **R3. A poor connection only makes it later.** It never steps back, stalls and then jumps, or shakes.
- **R4. How late is not set.** How it looks today is fine (2026-12-10; measured then, 150 to 300 ms behind).

Checked by: `GameTests "[copy-clock]"`, `"[copy-clock][net]"`, `UnitTests "[copy-correction]"`, on the duo
`copy-strafes-with-host`, `copy-poses-every-frame-guest`, and no duo scenario for a poor connection.
