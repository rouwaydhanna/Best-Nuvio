## Navigation and look
- The profile sits on the left of the top menu; selecting it opens the profile switcher in the menu itself. Settings and the clock sit on the right.
- The central navigation expands when it gets focus. Names only appear when there is room, without overlapping during the animation.
- Roboto Condensed is now used for titles and metadata on Home, collections, profiles and source screens. Action buttons keep the app's normal font.

## Search and Explore
- Search shows recommendations and interests before you type, with a keyboard of uniform keys and more space between the letters.
- Explore is back in the menu as its own screen. In layout settings you can choose where Discover appears.
- Type, catalog and genre filters organize the grid. When you reach the end of the loaded titles, the next page is fetched automatically.

## Sources and plugins
- The source list scrolls to the last result, has type and resolution filters in a panel over the list, and a centered loading indicator.
- Addon manifests are queried in parallel and searchable catalogs join Search as soon as they arrive. This cuts the wait caused by slow providers.
- Sources from addons such as Comet go through the same parsing and selection as the full list, with configuration URLs preserved.
- JavaScript plugins can be added by HTTPS URL in Settings > Content > Plugins. On LG, a local service runs the providers and merges their sources with the addons' sources.

## Accounts and playback
- The Simkl connection uses the updated OAuth device flow, fixing the HTTP 400 error when requesting the code. The Trakt QR code and code were rearranged to fit on screen.
- Trakt and Simkl keep their link per profile. Progress and lists sync with the matching account.
- For series, Continue Watching prefers the episode thumbnail. The preview while seeking is smaller, stays visible longer and shows the marker on the TV.
