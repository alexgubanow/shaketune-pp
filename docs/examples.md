# Example graphs

All of them are drawn from generated recordings, not from a real printer.

## Input shaper

`AXES_SHAPER_CALIBRATION`

![Input shaper graph](input_shaper.png)

- **Top:** how strongly the axis vibrates at each frequency. One narrow peak is good. The red line is what
  remains with the recommended shaper, and it should stay in the green band.
- **Middle:** how much of a vibration each shaper lets through.
- **Bottom:** the sweep over time. Only the diagonal should be bright. A vertical line means that something
  vibrates at that frequency all the time, such as a fan.
- **Right:** for each shaper its frequency and the highest acceleration that keeps corners sharp.

## Belts

`COMPARE_BELTS_RESPONSES`

![Belts graph](belts.png)

The belts of this example differ: belt B has its main peak 4.8 Hz higher, which usually means that it is
tighter, and a peak of its own at 78 Hz.

- **Left:** both curves should lie on top of each other. Green crosses are peaks that belong together, a red one
  has no partner on the other belt.
- **Right:** the red line should stay close to the diagonal, between the dashed lines.

## Vibrations

`CREATE_VIBRATIONS_PROFILE`

![Vibrations graph](vibrations.png)

- **Energy by speed:** print at speeds with a green background. The red curve is the loudest of X, Y and the
  diagonals, the crosses are speeds to avoid.
- **Energy of the main directions:** tells which direction a loud speed belongs to. In this example only the
  motor that moves at 45° is loud at 68 mm/s.
- **Round heatmap:** the direction of the movement is the angle, the speed is the distance from the middle.
- **Frequency profile:** the two motors should look alike.

## Static frequency

`EXCITATE_AXIS_AT_FREQ CREATE_GRAPH=1`

![Static frequency graph](static_frequency.png)

Touch one part after another while it shakes, for a few seconds each. Here the part held at 5 s matters a
little, and the one held at 12 s is the one that vibrates. Keep your hands away from the belts and the
moving head.

## Axes map

`AXES_MAP_CALIBRATION` has no graph, it answers in the console:

```
Axes map of [adxl345]
The one in use is right: x, z, -y
X is tilted by 0.4 degrees
Y is tilted by 0.7 degrees
Z is tilted by 3.1 degrees
Gravity 10.15 m/s^2
```
