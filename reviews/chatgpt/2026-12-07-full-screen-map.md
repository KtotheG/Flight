# Full-screen map candidate v0.4.1

The 1024×600 screen uses the map as its background. Location, status, source
attribution, aircraft and weather details, and controls overlay the map.
The **Hide details** button collapses the right panel for a wider view.

Both imagery providers now receive matching 1024×600 requests. Aircraft use
the same viewport geometry. The cache key includes a new version so files
cached for the older panel layout cannot be stretched or misaligned.
Existing saved home and preferences continue to use their existing records.

The host core and data suites passed. The SDL pointer workflow exercised the
full-screen bounds, detail toggle, weather scrolling and report replacement.
It decoded 1024×600 USGS and NASA imagery from the same test bounds and
captured the [simulator framebuffer](sdl-full-screen-map.png). Both target
revisions compiled and all flash segment checksums matched after extraction.
Physical hardware validation is still pending.
