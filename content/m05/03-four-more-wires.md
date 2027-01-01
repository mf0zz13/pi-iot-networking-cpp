# Four more wires: the sensor on the breadboard

**Where we are.** In module 03 you wired three LEDs and a button, and left the header pins 1, 3, 5 and 9 free for a reason. Lessons 1 and 2 explained what will happen on two of them. Now the sensor goes on the breadboard. It needs four wires, and none of the old ones moves.

**No TMP102 yet, or no description of your breakout?** Read this lesson without wiring, and go on. Lesson 4 shows how the course works without it.

> **Safety:** The two rules from module 03 still hold. **Wire only while the Pi is shut down and unplugged. Nothing on this breadboard ever touches a 5 V pin.** If something gets hot or smells, unplug the Pi first and think afterwards.

## 3.3 volts, and why it matters twice

Until now no supply pin was in use. The LEDs get their current from the GPIO pins. The sensor is a chip that works all the time, so it needs a supply: **3V3 at header pin 1**.

Right beside pin 1 is pin 2, and that is 5 V. Two things would go wrong there:

- The chip works from 1.4 V to 3.6 V. 5 V is far more than it is built for.
- The breakout's own pull-ups go to its supply pin. With 5 V there, they lift SDA and SCL towards 5 V as soon as everybody lets go, and those two wires lead straight into the processor. The Pi's pins don't tolerate more than 3.3 V.

So a wire that is one pin off can destroy the sensor **and** the Pi. That is why this lesson counts pins three times.

## The pins

Hold the Pi as in module 03, with the USB sockets pointing down. All four new wires go into the **left** column of the header, at the top:

```text
              pin   pin
 V+   3V3  -->  1  |  2   5V   KEEP AWAY
 SDA GPIO2 -->  3  |  4   5V   KEEP AWAY
 SCL GPIO3 -->  5  |  6   GND
     GPIO4      7  |  8   GPIO14
 GND       -->  9  | 10   GPIO15
     (red)     11  | 12   GPIO18
  (yellow)     13  | 14   GND   (the - rail)
   (green)     15  | 16   GPIO23   (button)
```

| Breakout | Header pin | Name |
|---|---|---|
| `GND` | **9** | GND |
| `SDA` | **3** | GPIO2 |
| `SCL` | **5** | GPIO3 |
| `V+`, `VCC` or `3V3` | **1** | 3V3 |

The sensor's ground goes to pin 9, and the − rail of the LEDs to pin 14. Inside the Pi both are the same metal. Pin 6 is ground as well, but it lies directly below the two 5 V pins, so we leave it alone.

## One line in the description, before any wire

`ADD0` chooses the chip's address by what it is joined to, and on most breakouts it is already joined to something, out of sight. Look into the description or the drawing of your breakout, and find that line:

| The description says | What you do |
|---|---|
| address `0x48`, or `ADD0` is joined to GND | good: go on. `ADD0` gets no wire |
| another address, or `ADD0` is joined to `V+`, `SDA` or `SCL` | don't wire it yet. Set it to `0x48` as the maker describes, or use another breakout |
| nothing | don't wire it. Ask the seller, or take a breakout that says it |

> **Safety:** Never join `ADD0` to `GND` with a wire of your own because an address is wrong or unknown. If the breakout already joins `ADD0` to `V+`, your wire leads from 3.3 V straight to ground: a short circuit, as soon as the Pi has power. If it joins it to SDA or SCL, your wire holds the bus down.

## The place on the breadboard

The right half of the board, columns f to j, is empty down to row 23. Most breakouts have their pins in one row. Put those pins into **column g**, with the little board lying over h to j. Then column f stays free for the wires:

```text
         a b c d e     f g h i j
  8      W R . . .     w P # # #
  9      . | . . .     w P # # #
 10      . | . . .     w P # # #
 11      . | . . .     w P # # #
 12      . R . . L     . P # # #
 13      G . . . s     . P # # #

 P  pin of the breakout     #  under its board
 w  new wire to the Pi, in the row of its pin
 left half: the yellow LED from module 03
```

Each pin must stand on a strip of its own. Two pins on one strip would be joined. Remember that a row has two strips, a to e and f to j (module 03). So the sensor and the yellow LED's parts share row numbers, and the gap still keeps them apart.

**The order of the six pins differs from board to board**, so your four wires may be in other rows than here. Go by the printed labels, and not by this picture.

Does your breakout have two rows of three pins? Then set it across the gap, with three pins on each side, in rows that are empty on both sides: below the button, for example in rows 28 to 30. Here two pins share a row number, and stand on different strips, because the gap lies between them. Each wire goes into a free hole of its pin's strip, on the same side of the gap.

```visual
file: sensor-on-the-board.svg
caption: The board from module 03, pale, and the four new wires. The labels on your breakout may stand in another order.
text: On the left is the header of the Pi with its pins 1 to 18, on the right the breadboard with the columns a to j and the rows 1 to 26. The circuit from module 03 is drawn pale: three LEDs with their resistors, the button, five wires to the Pi and four jumpers. Nothing of it moves.
  The breakout with the TMP102 lies on the right half. Its six pins stand in column g, in rows 8 to 13, and its board covers the columns h to j. In this example the labels are, from top to bottom, GND, SCL, SDA, V+, ADD0 and ALT.
  Four new wires start in column f, each in the row of its pin. From row 8, GND, a wire goes to header pin 9. From row 9, SCL, to pin 5. From row 10, SDA, to pin 3. From row 11, V+, to pin 1. ADD0 and ALT get no wire.
  Header pins 2 and 4, directly beside pins 1 and 3, are marked: 5 V, keep away.
  If your breakout has another order, the wires start in other rows. They still end at the same header pins.
```

## Build it, in this order

**1. Switch off and unplug.** `sudo poweroff`, wait until the green light has stopped blinking, and pull the USB-C plug.

**2. The breakout first.** Only one whose description says `0x48`. Press it into the breadboard, away from the Pi. It needs a firm push. `ADD0` and `ALT` get no wire.

**3. Ground, then the bus, then the supply.** One male-to-female wire at a time. Count the pins each time, from the top of the left column:

| | From the row of | To header pin |
|---|---|---|
| 1st | `GND` | 9 |
| 2nd | `SDA` | 3 |
| 3rd | `SCL` | 5 |
| 4th | `V+` | 1 |

Why this order? Every voltage is measured against ground, so ground is there first. The supply comes last, when everything that it feeds is finished.

**4. Check before you connect the power.** Follow each wire with your finger, from the header to the printed label:

- [ ] The description of the breakout says address `0x48`, or `ADD0` joined to GND. No wire of yours touches `ADD0`.
- [ ] Header pin 1 leads to `V+`, and to nothing else.
- [ ] Header pin 3 leads to `SDA`, and pin 5 to `SCL`.
- [ ] Header pin 9 leads to `GND`.
- [ ] **Header pins 2 and 4 are empty.**
- [ ] Nine wires leave the Pi now: from pins 1, 3, 5, 9, 11, 13, 14, 15 and 16.
- [ ] The wires at 11, 13, 14, 15 and 16 are where they were.
- [ ] Every pin of the breakout stands on a strip of its own, `V+` and `GND` above all, and no bare metal touches other bare metal.

> **Safety:** The points about `ADD0`, about header pin 1 and about pins 2 and 4 are the ones that destroy hardware when they are wrong. If you aren't sure, take the wire at pin 1 out again, and count once more.

**5. Now the power.** Plug in the USB-C cable. The LEDs stay dark, as before. If anything gets warm, pull the plug at once. Otherwise wait a minute and log in.

The processor warms the board and the air around it, and the sensor measures its own temperature. So lay the breadboard as far from the Pi as the wires allow. Otherwise your thermometer reports the Pi.

## First look, without any I2C

Two quick tests, before the sensor says its first word.

**Is the old circuit still right?** Since the login in step 5 you are in your home folder, so go to the course folder first:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ ./build/m03/led_walk
```

`led_walk` lights red, yellow and green, one after the other. If the shell says `No such file or directory`, no wire is to blame: the program of module 03 isn't built any more. Build it again, and repeat the test:

```text
pi@sentinel:~/course/code $ cmake -S m03-gpio -B build/m03
pi@sentinel:~/course/code $ cmake --build build/m03 --target led_walk
```

If one LED stays dark, a wire probably came loose. Look for it with "Nothing lights up" in module 03, lesson 3, and leave the sensor's four wires in. The search ends with step 6 of that lesson, the check before the power, and there **one point is out of date**: it wants pin 1 empty, and no wire but the five old ones. In its place, take the list in step 4 above, with all nine wires. The rest of step 6 still holds.

**Does the bus rest?** In lesson 1 both wires were `hi` with nothing connected. They still should be. Expected on the Pi, if I2C is not switched on yet:

```text
$ pinctrl get 2,3
 2: ip    pu | hi // GPIO2 = input
 3: ip    pu | hi // GPIO3 = input
```

A `lo` means that something holds a wire down all the time. Then switch off, unplug, and look for SDA or SCL on one strip with `GND`.

This test can't tell you whether SDA and SCL are swapped, because both rest high. It can't tell whether the sensor has power either. For that, somebody has to call it.

> **On the bench:** Take a new photo from straight above, and keep it with the one from module 03. This is the complete circuit of the course. You won't add a wire again.

## Check yourself

1. A friend says: "The sensor only ever pulls wires low, so its supply voltage can't hurt the Pi." What is wrong with that?

<details><summary>Answer</summary>The breakout's pull-ups. They lead from SDA and SCL to its supply pin. With 5 V there, the wires rise towards 5 V whenever nobody pulls, and that is most of the time.</details>

2. You wired everything as in the table, and then notice that your breakout has the order `VCC SDA SCL GND`. Is that a problem?

<details><summary>Answer</summary>Not if you followed the labels. The order on the breakout decides only which row a wire starts in. What counts is that <code>GND</code> ends at pin 9, <code>SDA</code> at 3, <code>SCL</code> at 5 and <code>VCC</code> at 1.</details>

3. `pinctrl get 2,3` shows `hi` twice. Which wiring mistakes are still possible?

<details><summary>Answer</summary>Nearly all of them: SDA and SCL swapped, <code>V+</code> or <code>GND</code> not connected, the wrong row. The test only rules out a wire that is held at ground.</details>

## Recap

- Switch off and unplug. Then ground at 9, SDA at 3, SCL at 5, and the supply at 1 last.
- 3.3 V, never 5 V: the breakout's pull-ups would carry 5 V into the processor.
- `ADD0` gets no wire. The description has to say `0x48` before you connect anything.
- Go by the printed labels, and follow each wire to both ends.

The chip has power and is waiting. The Pi's side of the bus is still switched off, and the next lesson changes that.
