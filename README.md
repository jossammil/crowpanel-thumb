# CrowPanel Thumb

A low M2 mount for the Elecrow CrowPanel 1.46-inch rotary display (DHR55146D), centered below the space bar. The flat base is 72 × 64 × 8.2 mm. The vendor model puts the dial’s highest point about 37 mm above the desk with 10 × 2 mm rubber feet installed. The keyboard in the preview is for scale. Try the flat base on your keyboard before printing the optional parts. [Elecrow hardware and 3D reference](https://github.com/Elecrow-RD/CrowPanel-1.46inch-HMI-ESP32-Rotary-Display).

## Print and assemble

| Part | When to use it |
| --- | --- |
| `thumb-base.stl` | Start here for the lowest position. |
| `thumb-tilt-7deg.stl` | Raises the keyboard-side edge 7°. |
| `thumb-flat-riser.stl` | Adds 3.4 mm if your cable needs more bend clearance while flat. |
| `thumb-battery-tray.stl` and `thumb-battery-key.stl` | Hold the 5 V USB battery beside the dial. The key joins the tray to the base in the flat configuration without a shoe. |

The two Bambu Studio projects use an A1 mini, a 0.4 mm nozzle, 0.20 mm layers, Generic PETG, four walls and supports off. Print the STLs in their supplied orientations. Use `CrowPanel Thumb.FCStd` for the part solids and `build_mount.py` to change dimensions and regenerate them.

1. With USB disconnected, set the CrowPanel in the base with its four-pin USB connector facing right and its reset and boot buttons facing left. Start all three M2 screws by hand from below. The mounting thickness is 3.2 mm at the screw seats, the same as the previous M2 carrier. Reuse screws from that carrier if they seated correctly. Otherwise choose a length after measuring the available thread depth and check that each screw seats before bottoming out.
2. Route the stock USB cable through the right opening with slack at the plug. Use a small zip tie through the two nearby slots on the cable jacket, beyond the four exposed individual wires. Keep the tie clear of the dial and verify that the plug and bent wires clear the desk. Fit four 10 × 2 mm adhesive rubber feet underneath.
3. Try swiping the screen and pressing and turning the dial with the base centered a few millimeters below the space bar. Make sure the keyboard clears the dial at full press and with the 7° shoe if used. The left opening gives access to the boot and reset buttons by lifting the assembly.
4. To attach a shoe, fit two standard M3 hex nuts in the base’s top pockets. Keep the CrowPanel and its feet installed. Use two M3 × 12 mm button-head screws for the 7° shoe, or two M3 × 10 mm button-head screws for the flat riser. Put a second set of 10 × 2 mm feet in the shoe’s bottom recesses. The shoe’s top pockets clear the base’s installed feet. Move the battery tray beside the dial when either shoe is fitted.

## Battery and charging

The board in your photo is marked **V1.1**. The BAT footprint is unpopulated and the stock cover has no battery socket. The published V1.0 charging schematic does not establish how the V1.1 pads and charger are populated. A direct cell would require a verified V1.1 power circuit, polarity and charge current, plus a connector or soldered harness. This build takes regulated **5 V through the existing USB lead** and leaves that circuit alone. The CrowPanel’s specified input is 5 V/1 A. [Elecrow hardware specifications](https://github.com/Elecrow-RD/CrowPanel-1.46inch-HMI-ESP32-Rotary-Display) · [V1.0 schematic](https://github.com/Elecrow-RD/CrowPanel-1.46inch-HMI-ESP32-Rotary-Display/blob/master/Eagle_SCH%26PCB/ESP32%20Display-1.46-V1.0.sch).

The tray is sized for the **Voltaic V25 USB-A Always On** pack, nominally 80 × 82 × 24 mm. It has two 5 V USB-A outputs that stay on with small loads. Confirm the pack dimensions and port layout before buying or printing. Set it in the tray with the USB-A face outward and use a reusable hook-and-loop strap up to 20 mm wide around the pack and the tray’s underside channel. Four more 10 × 2 mm feet keep the strap above the desk. In the lowest flat setup, insert the printed key from the top to join the tray and base, then lift the key out to detach them. [Voltaic V25 dimensions and Always On mode](https://voltaicsystems.com/v25/).

For wireless, plug the CrowPanel’s USB lead into one of the pack’s USB-A outputs and connect by Bluetooth. For wired use, move the same lead to a USB data port on the computer. Charge the pack with its own charger input. The pack’s Always On output should be switched off or disconnected when the dial is stored. Runtime needs a measurement with the actual unit.

## Firmware 0.3.1

Start with [firmware and Mac companion setup](FIRMWARE.md). It covers backing up the CrowPanel, flashing the wired and Bluetooth trackpad, trackpad gestures, setting North, Wi-Fi updates from an iPhone or iPad, connecting the Mac companion to AeroSpace and quota sources, and qualifying the Quest, phone and Honda media profiles. Earlier versions remain available as GitHub releases or local zips for rollback over USB.

## Mount verification

All five printable meshes passed closed-solid checks and both PETG projects sliced in Bambu Studio 2.9.2. The full base plate with both optional shoes estimated 1 h 57 min and 42.5 g. The battery tray with its key estimated 58 min and 23.0 g. The CAD cleared Elecrow’s STEP model and an assumed USB plug envelope. Check the actual plug projection, keyboard reach, and battery fit on your desk.
