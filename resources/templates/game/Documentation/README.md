# {{NAME}}

Created {{DATE}} with BASIC-256.

Move the ball with the arrow keys. It bounces off the edges of the window
with a sound. Press **Esc** to stop.

## Folders

- `main.kbs` is the main file with the game loop. **Run** always starts here.
- `Modules/edges.kbs` holds `ed_bounce`, which keeps the ball inside the
  window.
- `Assets/ball.png` is the ball and `Assets/bounce.wav` the sound it makes.

Every path in the project starts at the project folder, so `main.kbs`
loads its picture with `spriteload 0, "Assets/ball.png"` and the project
still works when you copy the whole folder somewhere else.

## Ideas

- Draw your own `ball.png` (keep it 32 by 32 pixels, or change `half`).
- Make the ball keep moving on its own and use the arrow keys to steer it.
- Add a second sprite and play a different sound when the two touch.
