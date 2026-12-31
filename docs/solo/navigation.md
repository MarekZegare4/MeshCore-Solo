# Navigation

Everything here works from the device's own GPS; no magnetometer or extra
hardware is needed (the MuziWorks Super IO's magnetometer is used when it's
there: see the Compass below). Distances and speeds follow Settings › System › Units
(metric or imperial).

## Trail

**Tools › Trail** records your route in the background while you use the rest
of the device (a pin in the status bar). Straight stretches are
stored as their two ends, so the 512 points cover a long route. **Left / Right**
switches between the **Summary** (distance, time, speed or pace), the **Map**
(your route, waypoints, people sharing their position, the target), the
**Height** profile and the point **List**.

**Stop** it, and the Summary shows what the trail came to: its length and
shape, the time, the climb, the time **In motion**, and the average speed or
pace while moving. **Signal** is the way on which a repeater had been heard in
the last ten minutes (when the status bar's bars are lit); its bar runs from
the start to the end, filled where there was signal. **Down** goes on to the
rest and the height profile where the screen is too small for all of it. A
saved trail shows the same once loaded; one recorded before 2.6 has no Signal.

The map fits itself to its **View** (in the trail menu on the map, kept
through a reboot): **All** (the trail, waypoints, people sharing, the route
followed, the target, you), **Trail** (the trail and the route followed),
**People** (the people sharing and the target) or **Waypoints** (the
waypoints and the target); you are always in. A view with nothing of its own
(People with nobody sharing) shows All. What's left out and off the map sits
on its edge. **Up / Down** zooms in and out in fixed steps (100 m to 50 km
across), centred on you; zooming out past the widest goes back to the view,
as does View in the menu. The scale is in the bottom left corner, the view
(when it isn't All) in the bottom right. On a one-button board the menu has
**Zoom in / Zoom out** instead.

**Hold Enter** for the trail menu: start / stop, mark a waypoint, the waypoint
list, **Track back** (back along the trail to where it started, guided as a
[planned route](#planned-routes) is: on any screen, with Off route), share
your position, the trail file, and the trail settings:

- **Min dist**: how far apart points are recorded.
- **Auto-pause**: pauses the trail after you stop for 1–5 minutes and resumes
  when you move, so breaks don't count.
- **Mark avg**: averages the GPS for 5–30 seconds when marking a waypoint.
- **Auto-save**: saves the trail when the device powers off, including a
  low-battery shutdown.

The trail lives in memory: save it (Trail file › Save) or turn on Auto-save
to keep it through a reboot. The two newest saved trails are kept: saving a
new one lets the older go, while a trail you saved and went on recording
replaces its own copy. **Trail file › Load** brings either back.

### GPX export

Open the [configurator](./configurator.md) on the Solo site in Chrome or Edge
and connect the device, over **USB** or **Bluetooth**. Its **Routes & trail**
tab lists the trail being recorded and the saved ones: open one, to trim it or
send it back as a route, or save it as a GPX, your waypoints included. Without
a browser, [the program in the terminal](./configurator.md#without-a-browser) shows
them on a map and saves a GPX too. Disconnect the phone app first if it's connected
the same way.

With USB connected, **Trail file › Export** on the device sends the trail by
itself: the configurator opens it as it comes.

> [!NOTE]
> **Wio Tracker L2:** the trail holds 32,768 points, every GPS fix 5 m or
> more from the last one (no simplification and no Min dist setting), about
> 160 km on foot. A copy on the SD card is updated every minute, so a restart
> or a flat battery doesn't lose it: the trail comes back at power-on, still
> recording if it was. It is drawn on the map and keeps up with your position.
> Its controls (start / stop, save, load, track back, reset) are in the map's
> **Map tools**, the settings in Settings › Map. Stopping it, there or in the
> quick panel, opens its summary: the numbers, then the height profile with the
> signal along its foot; **Summary** in Map tools opens it again, and a saved
> trail's **Profile** is the same card. **Load** lists the trails on
> the card, and the device's own two. **GPX** writes the trail to
> `trails/` on the SD card; take it off with the card as a USB drive
> ([Hardware](./hardware.md)) and open it in the configurator for a preview.

## Planned routes

A route planned on a computer (in any planner that saves GPX), put on the
device to follow. Open the GPX in the [configurator](./configurator.md#routes--trail)
(or `uv run solo.py route send walk.gpx`): it is simplified to what the
device holds, up to 4,000 points, keeping the bends. The device keeps eight.

**Tools › Trail**, hold Enter, **Routes...** lists them with their length.
Hold Enter on one: **Follow**, **Follow reversed** (the way back) or
**Delete**. While you follow it:

- The navigation view points to the next bend, not the end, with the
  distance left on the route and the time to its end.
- **Off route** with a tune when you stray more than 50 m, **Back on route**
  when you return, **Route finished** at the end.
- It keeps going whatever screen is up, and through a restart, picking up
  where you were.
- The Map home page draws it and shows how much is left; the Compass marks
  the next bend.

Hold Enter on the route you follow for **Show guide** (the navigation view) or
**Stop**. One route at a time: following another, or Track back, stops it.

Routes are kept on the flash, beside the messages, so only
[some boards](./hardware.md#features-only-some-boards-have) have them.

> [!NOTE]
> **Wio Tracker L2:** **Map tools › Route**: the routes, Follow / Follow
> reversed / Delete, and **Import** of a `.gpx` from the SD card (in
> `/routes` or the card's top folder). The route is drawn on the map under
> the trail.

## Waypoints

A waypoint is a saved spot (the car, a camp, water) with a short label, up to
16 of them, kept through reboots. Add one with **Mark here** at your position
(in the trail menu or at the end of the list), or **+ Add by coords** to type
coordinates. A GPX's waypoints go onto the device from the
[configurator](./configurator.md#routes--trail). The list starts with **Trail
start**, so you can always go back to where the trail began.

**Hold Enter** on a waypoint: Rename, Delete, **Send** (as a message to a
contact or channel) and **Set as target**.

> [!NOTE]
> **Wio Tracker L2:** up to 64 waypoints. The flag button on the map opens
> **Waypoints**: mark where you are, type coordinates, or tap a waypoint, the
> trail start or someone sharing live to navigate there. Hold a spot on the
> map to make it a waypoint or the target.

## Navigating to something

**Navigate** on a waypoint, a node in Nodes or a location in a message opens
the navigation view: the distance, the bearing **To** the target and your own
heading (**Hdg**), with the time to arrival once you're getting closer. Turn
until the two bearings match. The heading comes from your movement: it's set
once you've walked about 12 m in a straight-ish line, and after a turn it
follows within a few seconds on a bike, 10–15 s at a slow walk. Standing still
it keeps the last one (`--` until you've first moved). The time to arrival is
worked out from how fast the distance has been shrinking over the last ~15 s,
so it shows a few seconds after you set off.

**Tools › Compass** shows the same heading as a scrolling tape with the
degrees and direction. Where you're going (the next bend of a route, else the
Locator target) is a flag on the tape: turn until it's in the middle.

On the **MuziWorks Super IO** and the **MeshPager X2** the heading comes from the
magnetometer instead, so it follows where the device points, standing still too. Calibrate
it once first: **Enter** on the Compass (the X2: **Calibrate** in its options, OK),
then turn the device slowly every way until the ball is covered with dots; the result is kept when the fit is good. True
north is worked out from where you are (the magnetic declination, NOAA's WMM2025). The
console's `compass.align <degrees>` corrects what's left, pointing the device
at a known bearing; `set compass.decl auto` takes that back.

> [!NOTE]
> **Wio Tracker L2:** the target is drawn on the map with a line to it, and a
> bar along the bottom shows distance, bearing, heading and time to arrival
> (without a target the map has the whole screen). The Compass app is a
> turning dial, the target a green dot on it, with how far to turn and how
> far it is beside.

## Sharing locations

- **Once**: **Share my pos** in the trail menu sends your position to a
  contact or channel you pick.
- **A waypoint**: **Send** in the waypoint menu.
- **Live**: **Tools › Live share** sends your position while you move, to one
  contact or channel, for 1 to 12 hours. It only sends after you've moved
  (50–500 m) and never more often than you set; an optional heartbeat repeats
  it while you stand still.

With **Track loc** on in Live share, other people's shares show on the map
and in Nodes, with live distance and bearing.

Locations travel as ordinary text (`[LOC]lat,lon` for a live share,
`MECP/3/P05 lat,lon` for a position sent once, `MECP/3/C08 lat,lon label` for
a waypoint; see [location messages](./location-messages.md)), readable in the phone app and on other firmware. On the
receiving side, **hold Enter** on the message to navigate to it, save it or
set it as the target.

## Locator

**Tools › Locator** alerts you when you cross a circle around a target:
arriving at a waypoint, leaving it, or a person coming near or moving away.

- **Target**: a waypoint (a fixed place) or a contact (follows their live
  share, else their last known position).
- **Radius**: 50 m to 1 km.
- **Mode**: alert on arriving, leaving, or both.
- **Proximity beeper**: ticks faster as you get closer, even when the sound is muted.

**Set as target** in Nodes, the waypoint list or a message sets the target
in one step. The target shows as a flag on the map and the compass;
**Navigate** under it opens the navigation view.

## Map

The **Map** home page shows a small map on the left (your position, the
trail, people sharing their position and the target) and four lines beside
it: GPS, the trail's distance, live shares, and the distance to the target
(or the waypoint count when there is none). Following a route or Track back,
the route is drawn and the last line is how much of it is left.
It is framed by the trail map's View. **Enter** opens the trail map;
**hold Enter** shares your position.

> [!NOTE]
> **Wio Tracker L2:** a real map with offline tiles on the SD card. Drag to
> pan, +/− to zoom, the crosshair follows your GPS again. **Map tools ›
> View** (All, Trail, People, Waypoints, as above) fits the map to that and
> keeps it as the trail map's view.
>
> - **Download**: frame an area on the map and download its tiles over WiFi.
>   Downloaded areas can be renamed, refreshed or deleted. On the MeshPager
>   X2: put the cross on one corner, OK, then on the opposite one, OK (hold OK
>   to zoom).
> - **Live tiles**: with WiFi on, tiles for where you look are fetched and
>   cached, up to the size set in Settings › Storage.
> - **Heading up** (Map tools › Layers, or the needle on the map): the map
>   turns so that the way you face is up: by the compass where there is one,
>   else by the way you walk. The names stay upright, the needle shows where
>   north is. On the MeshPager X2: OK, then Left, once more when the map is
>   already on you.
> - **Map** (Map tools › Layers): what the map is drawn from. **Topo**
>   (OpenTopoMap, the default), **Light** and **Dark** (Esri's grey
>   canvases, no labels, up to zoom 16), **Satellite** (Esri World Imagery)
>   and **Esri Topo**. Each keeps its own downloaded areas and live tiles
>   (`/sdcard/maps-light`, `-dark`, `-sat`, `-esritopo`; Topo stays in
>   `/sdcard/maps`). The Esri layers are meant for personal use: their terms
>   don't cover downloading large areas.
>
>   The list comes from `/sdcard/layers.txt`, which the device writes with
>   these layers the first time the card is in. Edit it on a computer to
>   change, reorder, remove or add layers (at most 12). The device reads it
>   again after it restarts, which it does by itself once the card is given
>   back as a USB drive:
>
>   ```
>   [CyclOSM]
>   url = https://{s}.tile-cyclosm.openstreetmap.fr/cyclosm/{z}/{x}/{y}.png
>   folder = maps-cyclosm
>   attribution = © OpenStreetMap contributors, CyclOSM
>   maxzoom = 18
>   ```
>
>   Only `url` is needed: `{z}` `{x}` `{y}` (`{-y}` for a TMS server, `{s}`
>   becomes `a`). `folder` is `maps` or `maps-<something>` on the card
>   (default `maps-<the name>`); live tiles go to
>   `/sdcard/maps-live/<something>`. Tiles are 256 × 256 Web Mercator, PNG
>   or JPEG. A layer that can't be used is left out; delete the file to get
>   the list as it came. Check the server's terms before downloading areas
>   from it. Some servers turn other programs away (Wikimedia's does): the map
>   then says which one refuses.
> - **Vector regions** (only in a build with `-D MAP_VECTOR`, unfinished):
>   whole regions as packs made with `tools/maps/osm_vector.py`, copied to
>   the card.
>
> The minimap on the home screen shows your surroundings at a glance: you,
> the trail, people sharing their position and the target. Following a route
> or Track back, it frames the whole route with the next point on it, and its
> caption says how much is left. Tap it for the full map. The **Nodes** map is the same map with every node that
> has a position on it; Back returns to Nodes.
