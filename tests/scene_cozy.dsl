# A cozy scene: chair, bed, blanket. Run with:
#   ./ai-desktop-roommate --headless out.png --script tests/scene_cozy.dsl --seconds 8
EMOTE happy
SAY Hallo! Ich habe mir ein Bett gebaut.
PROP bed at=25
rect -120 0 240 20 r=4 fill=#8a5a2b stroke=#4a2c14 sw=2
rect -115 20 230 16 r=6 fill=#f4f0e6 stroke=#999 sw=1
rect -118 30 50 14 r=7 fill=#ffffff stroke=#aaa sw=1
anchor lie 0 36
facing left
END
PROP chair at=72
rect -22 0 7 56 fill=#7a4a22
rect 15 0 7 56 fill=#7a4a22
rect 15 56 9 75 r=3 fill=#8a5a2b stroke=#4a2c14 sw=2
rect -30 50 56 10 r=4 fill=#a56b34 stroke=#4a2c14 sw=2
anchor seat -2 60
facing left
END
PROP blanket at=25
layer front
rect -90 0 200 40 r=14 fill=#5b7fd0 pattern=stripes,#7a9be6,10 stroke=#2f4a8f sw=2
anchor hold 0 30
END
WALK 60
USE chair sit
WAIT 1
