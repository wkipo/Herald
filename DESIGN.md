# Thermostat4 Design Specification

Complete visual design reference for Figma. All values are exact pixel measurements from the LVGL implementation. Display is 480x320 px landscape, 16-bit RGB565.

## Color Palette

### Backgrounds
| Token | Hex | Usage |
|---|---|---|
| bg-screen | `#1E1E32` | Main screen background |
| bg-screensaver | `#0D0D20` | Screensaver background |
| bg-card | `#252540` | Card/panel backgrounds |
| bg-button-off | `#2E2E4A` | Entity button OFF state |
| bg-button-pill | `#303050` | Pill buttons (HEAT/ECO, nav, +/-) |
| bg-overlay | `#000000` @ 59% | Dimming overlay backdrop |
| bg-ss-card | `#404054` | Screensaver temp/humidity cards |
| bg-arc-track | `#383860` | Thermostat arc track, slider track |

### Borders
| Token | Hex | Usage |
|---|---|---|
| border-card | `#3C3C5A` | Card borders, dividers |
| border-button | `#3C3C58` | Entity button border (OFF) |
| border-pill | `#464668` | Pill button borders |
| border-ss-card | `#2E2E50` | Screensaver card borders |
| border-button-on | `#FF9030` | Entity button border (ON) |

### Accent
| Token | Hex | Usage |
|---|---|---|
| accent-primary | `#FF8C20` | Primary accent, titles, ON buttons, arc indicator |
| accent-light | `#FFAA40` | Gradient end, hover states |
| accent-knob | `#FFAA50` | Arc knob highlight, slider knob |
| accent-arc | `#FF8C30` | Arc indicator, knob base |
| accent-error | `#FF4010` | Factory reset, HEAT button ON |
| accent-success | `#3DAA5C` | ECO button ON, save confirmations |

### Text
| Token | Hex | Usage |
|---|---|---|
| text-white | `#FFFFFF` | Primary text, ON state text |
| text-button | `#D8D8F8` | Button label text (OFF) |
| text-secondary | `#B0B0D8` | Labels, subtitles |
| text-dim | `#8888A8` | Hints, tertiary info, "SET POINT" |
| text-subtle | `#585878` | Very light hints |
| text-dark | `#282848` | Screensaver touch hint |

### Screensaver-specific
| Token | Hex | Usage |
|---|---|---|
| ss-temp-value | `#FF9040` | Temperature reading |
| ss-temp-title | `#FFD5B8` | "TEMPERATURE" label |
| ss-humid-value | `#50CCFF` | Humidity reading |
| ss-humid-title | `#D5D5E2` | "HUMIDITY" label |
| ss-date | `#F7F7F7` | Date text |
| ss-separator | `#EDEDED` | Horizontal line |

### HEAT/ECO button text
| Token | Hex | Usage |
|---|---|---|
| heat-text | `#FF9040` | HEAT label (OFF state) |
| eco-text | `#4ECC70` | ECO label (OFF state) |

## Typography

| Token | Font | Size | Usage |
|---|---|---|---|
| display-lg | Montserrat | 48px | Time, setpoint value, temp/humid values, setup titles |
| body | Montserrat | 20px | All other text: buttons, labels, subtitles |
| icon | MDI Icons | 20px | Material Design Icons on entity buttons (4bpp, fallback to Montserrat) |

Only two font sizes are used in the entire UI: 48px and 20px.

## Component Specifications

### Card
| Property | Value |
|---|---|
| Background | `#252540` |
| Border | 1px `#3C3C5A` |
| Radius | 14px |
| Shadow | none |
| Padding | 0 (children positioned absolutely) |

### Entity Button

**Sizes:**
- With thermostat layout: 140 x 74 px
- Without thermostat (grid): 220 x 83 px

**OFF state:**
- Background: `#2E2E4A`
- Border: 1px `#3C3C58`
- Text/Icon: `#D8D8F8`
- Radius: 10px, padding: 4px
- Shadow: none

**ON state (checked):**
- Background: gradient `#FF8C20` -> `#FFAA40` (vertical)
- Border: 1px `#FF9030`
- Text/Icon: `#FFFFFF`
- Shadow: `#FF7010`, 18px spread, 2px offset, 180 opacity

**Internal layout (with icon):**
- Icon: x=8, vertically centered
- Label: x=34, vertically centered

### Thermostat Arc
| Property | Value |
|---|---|
| Size | 250 x 250 px |
| Range | 5-30 |
| Track width | 25px, color `#383860` |
| Indicator width | 25px, color `#FF8C30` |
| Knob | gradient `#FF8C30` -> `#FFAA50` (vertical), 4px padding |
| Setpoint label | Montserrat 48, `#FFFFFF`, centered, y offset -8 |
| "SET POINT" sublabel | Montserrat 20, `#8888A8`, centered, y offset +32 |

### HEAT Button
| Property | OFF | ON (checked) |
|---|---|---|
| Size | 76 x 46 px | same |
| Radius | 23px | same |
| Background | `#303050` | `#FF4010` |
| Border | 1px `#464668` | none |
| Text | `#FF9040` | `#FFFFFF` |
| Shadow | none | `#FF3000`, 14px, 1px offset |

### ECO Button
| Property | OFF | ON (checked) |
|---|---|---|
| Size | 76 x 46 px | same |
| Radius | 23px | same |
| Background | `#303050` | `#3DAA5C` |
| Border | 1px `#464668` | none |
| Text | `#4ECC70` | `#FFFFFF` |
| Shadow | none | `#30AA50`, 14px, 1px offset |

### +/- Buttons
| Property | Value |
|---|---|
| Size | 58 x 58 px |
| Radius | 29px (circle) |
| Background | `#303050` |
| Border | 1px `#464668` |
| Text | Montserrat 20, `#B0B0D8` |

### Navigation Button
| Property | Value |
|---|---|
| Size | 36 x 36 px |
| Radius | 18px (circle) |
| Background | `#303050` |
| Border | 1px `#464668` |
| Text | "N/M" Montserrat 20, `#B0B0D8` |
| Position | x=436, y=8 |
| Visibility | hidden when room_count <= 1 |

### Brightness Slider
| Property | Value |
|---|---|
| Size | 280 x 30 px |
| Range | 1-255 |
| Track | `#383860`, radius 10px |
| Fill (indicator) | `#FF8C20`, radius 10px |
| Knob | `#FFAA50`, 6px padding |

## Screen Layouts

### Room Screen - With Thermostat
```
480 x 320
+----------------------------------------------+
| [NAV 36x36] x=436 y=8                       |
|                                              |
| +----------+  +---------------------------+  |
| | LEFT     |  | RIGHT THERMO CARD         |  |
| | 156x304  |  | 300x304                   |  |
| | x=8 y=8  |  | x=172 y=8                |  |
| |          |  |                           |  |
| | Room Lbl |  | Curr Temp    (x=-245,y=12)|  |
| | -------- |  |                           |  |
| |          |  |    [ARC 250x250]          |  |
| | [Ent 1]  |  |    center-top y=16        |  |
| | 140x74   |  |                           |  |
| | y=42     |  |      22*C                 |  |
| |          |  |    SET POINT              |  |
| | [Ent 2]  |  |                           |  |
| | y=124    |  | [HEAT][-] [+][ECO] y=242  |  |
| |          |  |  x=7  x=89 x=153 x=217   |  |
| | [Ent 3]  |  +---------------------------+  |
| | y=206    |                                 |
| +----------+                                 |
+----------------------------------------------+
```

Entity buttons in left card: 140x74, x=8 offset from card edge.
Divider line at y=34, width=130, 1px `#3C3C5A`.
Max 3 entities when thermostat is present.

### Room Screen - Without Thermostat
```
480 x 320
+----------------------------------------------+
| [NAV 36x36] x=436 y=8                       |
|                                              |
| +------------------------------------------+ |
| | FULL CARD 464x304, x=8 y=8              | |
| |                                          | |
| | Room Label (center, y=12)                | |
| | ---------------------------------------- | |
| |                                          | |
| | [Entity 1]  [Entity 2]                  | |
| |  220x83      220x83                     | |
| |  x=8 y=42   x=236 y=42                 | |
| |                                          | |
| | [Entity 3]  [Entity 4]                  | |
| |  y=131       y=131                      | |
| |                                          | |
| | [Entity 5]  [Entity 6]                  | |
| |  y=220       y=220                      | |
| +------------------------------------------+ |
+----------------------------------------------+
```

2-column grid: col1 x=8, col2 x=236, gap=8px horizontal, 6px vertical.
Divider at y=34, width=430. Max 6 entities.

### Screensaver
```
480 x 320, bg #0D0D20
+----------------------------------------------+
|                                              |
|            HH:MM:SS                  y=30    |
|            Mont 48, #FFFFFF                  |
|                                              |
|         Monday, 22 March             y=100   |
|         Mont 20, #F7F7F7                     |
|                                              |
|  ----------------------------------------   | y=140, x=60, w=360
|                                              |
|  +----------------+  +----------------+      |
|  | TEMPERATURE    |  | HUMIDITY       |      |
|  | #FFD5B8        |  | #D5D5E2        |      |
|  |                |  |                |      |
|  |   23.5*C       |  |   45%          |      |
|  |   #FF9040      |  |   #50CCFF      |      |
|  | 185x100        |  | 185x100        |      |
|  | x=40 y=152     |  | x=255 y=152    |      |
|  +----------------+  +----------------+      |
|                                              |
|    Touch anywhere to return          y=-12   |
|    Mont 20, #282848 (from bottom)            |
+----------------------------------------------+
```

Cards: 185x100, radius 14, bg `#404054`, border 1px `#2E2E50`.
Title labels at y=12 inside card. Value labels centered with y offset +14.

### Dimming Overlay
```
Full screen 480x320, bg #000000 @ 59% opacity (150/255)

        +----------------------------+
        | Entity Name                | y=16
        | Mont 20, #FFFFFF           |
        |                            |
        | [====SLIDER=======O---]    | 280x30
        |                            |
        | 340 x 140, centered        |
        +----------------------------+

Card: 340x140, radius 14, bg #252540, border 1px #3C3C5A
Tap outside card to dismiss. Auto-dismiss after 3s.
```

### Setup Mode Screen (AP)
```
Card 400x280, centered on #1E1E32 bg

        +----------------------------+
        |      Setup Mode            | Mont 48, #FF8C20, y=16
        |                            |
        | Connect to WiFi:           | Mont 20, #B0B0D8, y=82
        | Thermostat-Setup           | Mont 20, #FFFFFF, y=108
        | Password: thermostat       | Mont 20, #B0B0D8, y=138
        |                            |
        | Then open in browser:      | Mont 20, #B0B0D8, y=174
        | http://192.168.4.1         | Mont 20, #FF8C20, y=200
        |                            |
        | Hold BOOT 3s to reset      | #585878, bottom y=-10
        +----------------------------+
```

### Setup Required Screen (STA)
```
Card 420x260, centered on #1E1E32 bg

        +----------------------------+
        |    Setup Required          | Mont 48, #FF8C20, y=20
        |                            |
        | Open in your browser:      | Mont 20, #B0B0D8, y=90
        | http://192.168.1.x/        | Mont 20, #FF8C20, y=118
        |                            |
        | WiFi: Network Name         | #8888A8, y=158
        |                            |
        | Hold BOOT 3s to reset      | #585878, bottom y=-12
        +----------------------------+
```

### Boot Button Detection Screen
```
Full screen, bg #1E1E32

        Release: Settings Mode       Mont 20, #FF8C20, center y=-10
        Hold 5s: Factory Reset       Mont 20, #8888A8, center y=+20

On 5s threshold:
        Factory reset!               Mont 20, #FF4010, center
        Rebooting...                 Mont 20, #8888A8, center y=+20
```

## Web Settings UI (HTML/CSS)

The web settings page served by ESPAsyncWebServer uses the same dark theme.

### Web Color Tokens
| Token | Hex | CSS Usage |
|---|---|---|
| body-bg | `#1E1E32` | Page background |
| input-bg | `#252540` | Form inputs, textareas |
| input-border | `#3C3C5A` | Input borders |
| card-bg | `#20203A` | Room section cards |
| scan-btn | `#3C3C6A` | Scan WiFi button |
| scan-btn-hover | `#5050A0` | Scan button hover |
| wifi-item-bg | `#2A2A48` | Scan result items |
| wifi-item-hover | `#3A3A58` | Scan result hover |
| reset-btn | `#882020` | Factory reset button |
| reset-btn-hover | `#AA3030` | Factory reset hover |
| submit-btn | `#FF8C20` | Save button |
| submit-btn-hover | `#FFAA40` | Save button hover |
| heading | `#FF8C20` | h1 titles |
| subheading | `#B0B0D8` | h2, h3, labels |
| hint | `#8888A8` | Hint text |
| text | `#E0E0F0` | Body text |
| ip-info | `#8888A8` | IP address display |

### Web Typography
- Font: `-apple-system, system-ui, sans-serif`
- Form max-width: 560px, centered
- Input padding: 10px, border-radius: 8px
- Button padding: 14px, border-radius: 10px
- Room section: border-radius 10px, 12px padding

### Web Responsive Breakpoint
At `max-width: 480px`: entity rows stack vertically (flex-direction: column).

## Icon Index Reference

| Index | Name | Index | Name |
|---|---|---|---|
| 0 | None | 20 | Door |
| 1 | Lightbulb | 21 | Garage |
| 2 | Lightbulb On | 22 | Window |
| 3 | Lamp | 23 | Blinds |
| 4 | Ceiling Light | 24 | Bed |
| 5 | LED Strip | 25 | Sofa |
| 6 | Power | 26 | Lock |
| 7 | Power Plug | 27 | Shield |
| 8 | Flash | 28 | Camera |
| 9 | Toggle Switch | 29 | Motion Sensor |
| 10 | Fan | 30 | Eye |
| 11 | Thermostat | 31 | Television |
| 12 | Radiator | 32 | Speaker |
| 13 | Snowflake | 33 | Coffee |
| 14 | Fire | 34 | Shower |
| 15 | Water | 35 | Washing Machine |
| 16 | Leaf | 36 | Robot Vacuum |
| 17 | Sun | 37 | Cog |
| 18 | Moon | 38 | WiFi |
| 19 | Home | 39 | Bell |

Font: `mdi_icons_20` (Material Design Icons, 20px, 4bpp). Icons are displayed as LVGL labels with the MDI font, positioned at x=8 inside entity buttons.
