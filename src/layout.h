// Visual tokens of the native port. The reference is Nuvio 1.0.1 legacy (webOS):
// modern hero, fixed rail and rows of posters. The Apple TV prototype remains
// in another build and does not define these values.
//
// Typography scale: FACT from the tvOS HIG. At 1080p, 1pt = 1px, so the
// values are literal. Title1 76 / Title2 57 / Title3 48 / Headline 38 /
// Body 29 / Caption 25. Body never below 29.
#ifndef NV_LAYOUT_H
#define NV_LAYOUT_H

#define NV_SCREEN_W        1920.0f
#define NV_SCREEN_H        1080.0f

// The legacy shell uses a 72dp rail (144px on the 1080p canvas) and starts the
// content 104px after it, as in the CSS .home-main + --home-content-start.
#define NV_LEGACY_RAIL_W        144.0f
#define NV_LEGACY_CONTENT_X     248.0f
#define NV_LEGACY_CONTENT_RIGHT 104.0f
// The ground truth, measured in both states: the content ALWAYS has 104 of
// inset, and the rail adds its 144 when it is open. They are not two
// layouts — it is `collapseSidebar` in layoutPreferences.js, which the owner's
// profile has set to true. With it collapsed the home starts at 104.
#define NV_CONTENT_PAD          104.0f

// FULL-SCREEN hero (`modernHeroFullScreenBackdropEnabled`, also true in the
// owner's profile). MEASURED: .home-modern-hero-media 1920x1062 at (0,0), image
// with `object-fit: cover` and `object-position: 100% 0`. The text block
// stays 640 wide, but at x = NV_CONTENT_PAD and starting at y=40.
// 1080 and not 1062. The 1062 came from measuring `.home-modern-hero-media` in the
// WEB app, and there 18px were left over because the browser window had a bar. On this
// TV the screen is exactly 1080, and the 18px the art did not cover showed up as a
// STRIPE at the bottom — that was the "hole/margin at the end of the background" the owner saw.
//
// MEASURED in the device capture: y=1060 gave (13,13,13), y=1064 jumped to
// (37,38,41) and stayed that way to the end of the screen, in any column.
//
// INVESTIGATED to the end, and the conclusion matters for whoever touches this later: the
// last 18px ARE NOT OURS. Proofs, in this order:
//   - with the hero at 1062 there was a stripe; going up to 1080 the stripe STAYED
//     the same, at the same y — so it was not the hero's size;
//   - changing the glClear color to magenta did not paint that region;
//   - drawing an opaque rectangle there did not paint it either;
//   - SDL_GL_GetDrawableSize answers 1920x1080 (it is in /tmp/nuvio-fps.txt).
// That is: SDL reports 1080 and the real GL surface has 1062. The stripe is the
// webOS compositor's background showing through, and no drawing by the app reaches it.
//
// It stays at 1080 anyway: it is the CORRECT value for the screen, the excess is
// discarded at no cost, and if a firmware returns the whole surface the art
// will cover it on its own.
#define NV_HERO_FULL_H        1080.0f
#define NV_HERO_FULL_COPY_Y     40.0f
// With the FULL-SCREEN hero the text block moves up: the web puts the logo at y=65 and the
// meta line at 257, against 135 and 327 in the strip hero. MEASURED in the
// logged-in session, which is the one that has `modernHeroFullScreenBackdropEnabled`. The port used
// the strip's numbers in both modes, and that is why all the text was 70px too
// low — it is what the owner described as a wrong margin.
// The synopsis stays at 411 in BOTH modes; only what is above it shifts.
#define NV_HERO_FULL_LOGO_Y     65.0f
#define NV_HERO_FULL_META_Y    257.0f
// In full screen the logo can be MUCH larger: 640 wide against the 440 of the
// strip hero. MEASURED in the logged-in session (.home-hero-logo = 640x160 at 104,65). The
// port capped it at 440 in both modes, and that is what made the title art
// small — one of the points the owner raised looking at the reference.
#define NV_LOGO_HERO_FULL_MAX_W 640.0f
// SECONDARY LINE, which only exists in full screen: "2H RESTANTES • 6.3 • EN".
// y=341, height 38, font 18 weight 600, rgba(255,255,255,0.88). It sits BETWEEN the
// meta line (257) and the synopsis (411); without it a gap was left in the middle of the
// block, which is part of what read as wrong spacing.
#define NV_HERO_FULL_SEC_Y     341.0f
// Breathing room between the bottom of the hero text block and the title of the first
// row, and between the lines of the block itself. It comes from the difference measured in the
// captures: the synopsis ends ~48px above the row title, and the block's lines
// are ~52 apart.
// Hero text block, READ from the web app's CSS and not estimated from the captures.
// `.home-modern-hero-copy` (components.css:6723) is a flex column with
// justify-content:flex-end and gap:16 — that is, ANCHORED AT THE BOTTOM, and the lines
// are 16 apart, not the 52/84 I had deduced from an image. The bottom:
//   bottom: var(--modern-rows-viewport-height) + var(--modern-hero-copy-bottom-gap)
//         = 52% of 1080 + 40 = 601.6  ->  block bottom at y = 478.4
// and the top of the rows falls at the same 518.4 that NV_SHELF_TOP already uses.
#define NV_HERO_COPY_GAP        40.0f   // --modern-hero-copy-bottom-gap
#define NV_HERO_COPY_LINE      16.0f   // gap do flex column

// BACK scancode in LG's SDL (SDL_SCANCODE_WEBOS_BACK). It is not in the
// standard SDL_scancode.h, which is why it comes as a number.
#define NV_SCANCODE_BACK 482
#define NV_SCANCODE_EXIT 505   // Back held down: the TV itself tells it from a press
#define NV_SCANCODE_BLUE 489 // SDL_webOS.h: SDL_WEBOS_SCANCODE_BLUE
#define NV_SCANCODE_RED 486 // SDL_webOS.h; taken app-wide by the log panel (log.c)
#define NV_SCANCODE_YELLOW 488 // SDL_webOS.h sequence (guide.c uses it in the Guide)
#define NV_SCANCODE_GREEN 487 // assumed: RED 486 .. BLUE 489 are contiguous (see guide.c)
// CH+/CH- on the LG remote. They existed in the sysroot's SDL_webOS.h and had no
// consumer — now they change channel in the player when a channel is on air.
#define NV_SCANCODE_CH_UP   480 // SDL_WEBOS_SCANCODE_CH_UP
#define NV_SCANCODE_CH_DOWN 481 // SDL_WEBOS_SCANCODE_CH_DOWN
// How long OK must stay pressed to count as a long press.
//
// 700 ms, and not the previous 500. The report was "I hold it and it ends up clicking
// twice": on a TV remote OK sinks with force and the release is slow,
// so an ordinary tap easily went past 500 and became a long press. 700 is the
// Android TV threshold, and the difference can be felt.
//
// THERE WAS NOT ONE THRESHOLD. The home used NV_HOLD_FEEDBACK_MS, a separate value
// of 110 ms whose name said "feedback" but which was the TRIGGER
// (`okHold >= 1.0f`) — that is, the home opened the poster menu at 110 ms,
// while the same gesture on the title page waited 500. A tenth of a
// second is less than an ordinary tap, and that was the "speed" in the report. The
// value was deleted: one measure, one place.
#define NV_HOLD_MS       700
// slice of the neighboring row that stays visible above/below the focused row
#define NV_SPY_NEIGHBOR 0.10f

// Safe area: the HIG asks for >=60pt from the edges; classic overscan uses 80-90 on
// the sides. Measured in the reference photos: matches 90.
// OFFICIAL tvOS safe area: 80px on the sides, 60px top and bottom (HIG
// Layout). The 90 that was here was a guess of mine.
#define NV_MARGIN_X      80.0f
#define NV_MARGIN_Y      60.0f

// In the modern legacy layout the art takes the top strip (72% of the width and
// ~650px of height); the rows viewport stays fixed at the bottom 52%.
#define NV_HERO_H       650.0f
// Measured in the device photo: the hero's button row ends at ~65% of the
// height, and the first row starts right below, showing up cut off. With the
// base at 150 the buttons went down to where the row header starts, and the
// two overlapped.
// Measured in the device photo: the hero's button row ends at ~69% of the
// height and the row header comes ~100px after. With the base at 380 there was
// too much margin between the block and the cards.
#define NV_HERO_BASE     570.0f
// From how much scroll the hero block starts to fade, and in how many px
// it disappears completely.
#define NV_HERO_FADE_INI 420.0f
#define NV_HERO_FADE_EXT 260.0f
#define NV_BG_DARK   0.40f   // how much the home background darkens the art
// From how much scroll the hero ART starts to fade, and in how many px
// it disappears. After that what is seen is the blurred background.
#define NV_HERO_ART_INI 300.0f
#define NV_HERO_ART_EXT 520.0f
#define NV_HERO_BUTTON_H   68.0f
#define NV_HERO_NBUTTONS      3
// MEASURED in the web app: .home-modern-hero-media at x=555, y=0, 1421x670, with the
// art in object-fit:cover. The gradients that dissolve the left edge and the bottom
// are in the GFX_HERO shader, with the stops noted there.
#define NV_HERO_ART_X   555.0f
#define NV_HERO_ART_W  1421.0f
#define NV_HERO_ART2_H   670.0f
// CSS (components.css:6755): .home-hero-logo in modern has height AND max-height
// --modern-hero-logo-max-height (200px), width min(100%, 440px), object-fit
// contain with object-position LEFT TOP. That is, the box is always 440x200 and
// the art sticks to the TOP of it — it does not grow from the bottom, which was what the
// port did. 160 was the measure of one specific art, not of the box.
#define NV_LOGO_HERO_H   176.0f   // was 200: the text below grew by the difference

// When a logo is TMDB's DARK VARIANT and needs to be tinted white.
//
// TWO conditions, and the second matters as much as the first. The numbers come from
// measuring the 40 logos in art/logo (average of the opaque pixels, chroma =
// max(RGB)-min(RGB)):
//
//   file     lum  chroma  decision
//   08, 19     0      0   TINT   — pure black, the wrong variant
//   07        17     19   TINT   — almost black
//   27        74     21   TINT   — dark gray, unreadable over the backdrop
//   01        63    124   passes — DARK RED: brand color, deliberate
//   24        76    255   passes — pure red
//   38        84     43   passes
//   20       129      0   passes — achromatic, but light
//
// Luminance alone will not do: it would fail 01 along with the blacks, and tinting
// a dark-red logo white trades one defect for another. Chroma alone
// will not either: it would fail 20, which is LIGHT gray and reads well. It is the conjunction
// that isolates exactly the wrong variant — dark AND with no color of its own.
//
// The luminance threshold is 80 and not 70 because of 27, which measures 74: with 70 it
// escaped by four points and kept disappearing on screen.
#define NV_LOGO_LUM_MIN     80
#define NV_LOGO_CHROMA_MAX   45
#define NV_LOGO_HERO_MAX_W 440.0f
// ABSOLUTE positions of the hero text block, measured in the web app with the home
// at the top. Before, this was anchored at the BOTTOM (base = 1080 - NV_HERO_BASE) and
// stacked upward, which is how the Apple app does it — the side effect was the
// text going down as the synopsis grew and touching the first row's title. On
// the web each line has a fixed place:
//   logo      y=135  (h 160)
//   meta      y=327  (font 21, weight 500, rgb(179,179,179))
//   synopsis  y=411  (width 640, font 22, h 89 in 2 lines)
// and row 0 starts at 518, right below the 500 where the synopsis ends.
#define NV_HERO_LOGO_Y   135.0f
#define NV_HERO_META_Y   327.0f
#define NV_HERO_SIN_Y    411.0f
// 560 is the default theme's value; the TV falls under the `.legacy-webos` rule
// (components.css:19171), which returns 640 for meta, secondary AND synopsis — with
// 560 an episode's meta line broke into two or three lines.
#define NV_HERO_SIN_W    720.0f

// EDITORIAL COLLECTIONS HERO. A collection's art is already a finished 16:9
// composition (gradient, light and breathing room); the text should not compete with a
// second large cover on the right side. The positions follow the Awards screen
// reference: group at the top, the list's real logo at center-left and the action
// touching before the row header.
#define NV_COLLECTION_HERO_GROUP_Y      182.0f
#define NV_COLLECTION_HERO_LOGO_Y       258.0f
#define NV_COLLECTION_HERO_LOGO_MAX_W   520.0f
#define NV_COLLECTION_HERO_LOGO_MAX_H   150.0f
#define NV_COLLECTION_HERO_CAPTION_Y    448.0f
// line-height do CSS: sinopse 22*1.35, meta 21*1.25, secundaria 18*1.35.
#define NV_LD_HERO_SIN   34
#define NV_LD_HERO_META  28
#define NV_LD_HERO_SEC   28
// MEASURED in the web app: the first row's title is at y=518 and the cards at
// y=564. The "2/3 of the screen" rule that was here is from tvOS's productTemplate,
// and is not ours: on the web the rows go up over the bottom of the hero
// art (which goes to 670), instead of starting after it.
#define NV_SHELF_TOP     518.0f   // top of the first row's header
#define NV_SHELF_TOP_BARE 196.0f  // the same with the spotlight off: right under the top bar
// HOW MUCH THE ROWS GO DOWN WHILE FOCUS IS ON THE FEATURED ITEM.
//
// The featured item stopped being decoration and became the first "row" of the home: it
// receives focus, moves sideways and has a button. While it is in focus, the rows
// go down — they do not disappear — because what is in focus must be the subject of the screen
// and it still has to be clear that there is content below.
//
// 260 came from the calculation of showing the WHOLE row (46 of header + 236 of
// card, from 778 to 1060). On 19/09 the owner asked for the opposite, looking at the TV:
// "make the hero even bigger, leave only 15% of the next row showing".
// 15% of a 236 card is 35 px: the card starts at 1045, the header 46
// above, at 999, and 999 - 518 = 481. The header stays whole — it is what
// says "there is more below" — and only the top edge of the cards peeks out. The featured
// text block goes down with it (see drawHero), so its distance to the
// row header does not change.
#define NV_HOME_HERO_PUSHES 481.0f
// Height and breathing room of the featured button (the "Ver titulo"), and the same measure as
// the NV_HERO_BUTTON_H that the hero layout already used for the actions row.
#define NV_HOME_HERO_BUTTON_GAP 26.0f
#define NV_LEGACY_ROW_HEAD_H 46.0f // title + margin to the cards (564 - 518)

// The four visual sections that the Apple TV home uses, each with its own
// proportion — OBSERVED in the reference photos:
//  1. HERO      16:9 full-bleed art that SWITCHES by itself (carousel + dots)
//  2. CARD      ordinary 16:9 landscape, the default row
//  3. POSTER    2:3 portrait, used in the Top 10 beside the numeral
//  4. DESTAQUE  large card with a metadata block below ("Assista em seguida")
// OFFICIAL widths from the tvOS grid table (they add up to 1760 = usable area):
//   4 columns -> 410   |   5 -> 320   |   6 -> 260   |   8 -> 184
// MEASURED in the web app running at 1920x1080 (getBoundingClientRect, not a read of
// CSS): .home-content-card = 212 x 322, first card at x=248, second at
// x=520. The previous values came from the tvOS grid and were wrong on both:
// height 318 (the "neat" 212 x 1.5 that the web does not use) and gap 24.
#define NV_CARD_W        212.0f
#define NV_CARD_H        322.0f
// 24, and the 60 that was here was a MEASUREMENT ERROR. The calculation "520 - 248 = 272 of
// step, minus 212 of the card = 60" measured a state with the card EXPANDED by
// focus; the step at rest is another.
//
// MEASURED in the reference app (com.nuvio.tv on the TCL, 1920x1080, column-by-column
// gutter detection): card 210, gutter 24.0 px in all consecutive
// occurrences, step 234. The web CSS agrees: `--home-track-gap: 24px` in
// `.home-layout-modern`. Two independent sources against a calculation done
// on top of the wrong state.
//
// Effect: from ~6.6 to ~7.8 posters per screen, and the row stops looking
// sparse — which was the opposite defect to the one the old comment said it fixed.
#define NV_CARD_GAP      24.0f
// Large editorial cards grow 6% when focused. The common gap was almost
// entirely consumed by the side expansion; this value preserves about 24px
// visible between the large cards even in focus.
#define NV_CARD_GAP_BIG 40.0f
// MEASURED step between rows: row 0's title at y=518, row 1's at
// y=934 -> 416. Of these, 46 are from the header to the cards (518 -> 564) and 322 are the
// card, leaving 48 of breathing room between one row and the next.
#define NV_ROW_GAP  48.0f

// LANDSCAPE POSTER (`modernLandscapePostersEnabled`). MEASURED in the web app with the
// preference on: `.home-poster-card.is-landscape` = 318 wide, frame
// 314x178.875 (16:9) with a 2px border around -> box 318x182.9.
//
// Where the 318 comes from: the modern layout's stylesheet defines
// `--home-landscape-poster-width: calc(var(--home-poster-width) * 1.5)` and
// `--home-landscape-poster-height: calc(... * 0.5625)` over the
// `--home-poster-width: 212px` of the modern layout itself (components.css:6462).
// It does NOT come from `posterCardWidthDp`: the inline variable that
// `buildModernHomeSizingStyle` writes (399x225 for 120dp) is overridden, and
// that was CHECKED in the running app — changing the variable to 300px did not move a
// pixel of the card.
//
// The landscape row also tightens the vertical step: `--home-row-gap` drops from 32
// to 24 in `.home-modern-landscape-posters` (components.css:6473).
#define NV_CARD_LAND_W   318.0f
#define NV_CARD_LAND_H   182.9f   // 178.875 of frame + 2px of border at top and bottom
#define NV_CARD_LAND_ART 178.875f
#define NV_ROW_GAP_LAND 24.0f
// The landscape card's caption sits INSIDE the frame: left/right 14, bottom 12,
// max width 76% of the card, over a gradient that covers 54% of the height.
#define NV_LAND_COPY_PAD  14.0f
#define NV_LAND_COPY_BASE 12.0f
#define NV_LAND_COPY_MAXW 0.76f
#define NV_LAND_VEIL       0.54f

// Label below the poster (`posterLabelsEnabled`). `.home-poster-copy`: padding
// 8px 2px 0, fixed height `--home-poster-copy-height: 74px`, title 16/500 and
// subtitle 13/400 rgba(255,255,255,0.7).
//
// ATTENTION: in the MODERN layout the stylesheet hides this block —
// `.home-screen-shell.home-layout-modern .home-poster-copy { display: none }`
// (components.css:7334) — and that is why the web's Settings screen does not even show
// the option when the layout is modern (`!isModernLayout` in settingsScreen.js:4050).
// The port draws the block when the preference is on; see the note in home.c.
#define NV_POSTER_COPY_H   74.0f
#define NV_POSTER_COPY_PADT 8.0f
#define NV_POSTER_COPY_PADX 2.0f

#define NV_POSTER_W      212.0f
#define NV_POSTER_H      322.0f
// The Top 10 reserves space below the poster for the genre label.
#define NV_TOP10_LABEL   38.0f
#define NV_POSTER_NUM_W  118.0f   // strip of the Top 10's giant numeral

// CORRECTED after a reference photo: on Apple TV the large card's metadata
// sits INSIDE the art, overlaid at the bottom over a dark veil — not below
// it. The title's logo appears embedded in the key art itself.
// Measured by proportion in the photos: the large card takes ~40% of the screen width
// (~760px in 1920). And it is NOT 16:9 — comparing the height in the Apple TV photo, the
// proportion comes out near 3:2. Since our source art is a 16:9 backdrop, the
// shader crops (cover) instead of stretching; without that the image deforms, which was
// exactly the defect that showed up in the first attempt.
#define NV_HIGHLIGHT_W    419.0f
#define NV_CW_PAD          18.0f
#define NV_CW_BAR_H         4.0f
#define NV_CW_BAR_BOTTOM   10.0f
#define NV_CW_BADGE_PAD_X  14.0f
#define NV_CW_BADGE_PAD_Y   8.0f
#define NV_CW_BADGE_RADIUS  7.0f
#define NV_HIGHLIGHT_H    236.0f   // continue watching: 419 x 236
                                  // (16:9 -> 3:2 -> 4:3 -> +20%: each step was
                                  //  compared side by side on the TV)

// Panoramic editorial row "Destaques". This is the existing option; the
// 4:3 format below is additional and does not replace this card.
#define NV_HIGHLIGHT_EDITORIAL_H 320.0f
#define NV_HIGHLIGHT_EDITORIAL_W 568.0f

// Larger editorial variant, observed in the "For You - Movie" row: the card is
// almost square, but keeps 4:3. The frame uses cover to fill everything.
#define NV_HIGHLIGHT_SQUARE_H 405.0f
#define NV_HIGHLIGHT_SQUARE_W (NV_HIGHLIGHT_SQUARE_H * 4.0f / 3.0f)

// Hero carousel: time on each art and crossfade duration.
#define NV_HERO_INTERVAL_MS  7000
// ERASE the old art, do NOT dissolve one into the other.
//
// MEASURED on the reference (device screenrecord, timestamped frames,
// three hero switches on the home, RIGHT key on "Continue watching"):
//   - the art stays intact until ~90 ms after the key (input latency);
//   - from there it FADES OUT, and reaches alpha 0 at ~450 ms after the key,
//     that is ~330 ms of fade;
//   - the screen is TRULY EMPTY (just the background) for a time that depends on
//     loading: I measured 120 ms with the art cached and 780 ms without;
//   - the new art comes in with a HARD CUT, in A SINGLE FRAME. In one of the switches the
//     luminance of the art region jumped from 20.5 to 93.1 between two consecutive
//     frames (+72.5), and in the following 1.8 s the recorder did not emit a single
//     frame — nothing moved. There is no fade-in.
// There is no crossfade at any moment: the old art and the new one never appear
// together. It was 900 ms of blending, almost triple the time and the wrong shape.
// 180 since 1.5.97, with the NEW art easing OUT (visible from the first
// frames) instead of the symmetric curve: the switch reads as immediate.
#define NV_HERO_FADE_MS       180.0f
#define NV_ART_FADE_MS        240.0f   // 2.0: one big picture into the next
// REST BEFORE SWITCHING THE HERO. The background only follows focus after it
// STOPS for this long.
//
// Without this, crossing a row of 12 cards switched the hero 12 times: the art
// flickered at every step (the owner: "in the other app, if I go quickly past the
// posters, it keeps the art that was there until I stop on the movie") and, worse, each
// switch REQUESTED A 1920 TEXTURE — ~8 MB each. Twelve of them in two seconds
// blow the cache budget and evict precisely the posters that are on
// screen, which is the other complaint ("still not all the posters show up"). The
// two things were the same defect.
//
// 220 ms: above the repeat interval of a held D-pad (~130 ms on this TV),
// so crossing the row triggers no switch; and short enough that
// stopping on the card and seeing the background respond feels immediate.
//
// 160 since 1.5.97 (Roro: "a slight delay, max 0.5 s, before the spotlight
// changes"): still above the held D-pad's repeat, and an ISOLATED press skips
// the rest entirely (NV_HERO_STEP_ISOLATED_MS), so this only applies when the
// person is walking quickly.
#define NV_HERO_REST_MS    160
// A focus step that comes this long after the previous one is a single press,
// not a held key or a burst: the person is going to look at that card, so the
// hero starts loading its art at once instead of waiting for the rest. A held
// key repeats every ~130 ms (after an initial ~450 ms), which stays below this,
// so crossing a row still switches nothing until the focus stops.
#define NV_HERO_STEP_ISOLATED_MS 300
// CAP ON THE WAIT FOR THE HERO ART, after the rest.
//
// The hero switch only happened with the new texture ALREADY DECODED, and meanwhile
// the OLD art stayed on screen. For 200 ms that is right — it avoids flicker
// while walking along the row. For three seconds it is a LIE: the focused
// card is already another title and the hero still shows the previous one. It was issue #21,
// reported with video: "the title that is focused and the hero image shown on
// screen don't match for a moment".
//
// Past this deadline the switch happens anyway and the hero shows the new title's
// PLACEHOLDER (drawPlaceholderHero), which already existed for the case of an
// item with no art. A neutral placeholder of the RIGHT title is better than perfect art
// of the WRONG title — the screen stops claiming something false, which is the real defect
// here; the slowness is only the cause.
//
// 400 ms: with the art cached the switch happens before that and the deadline is never
// reached; it only shows up when there is network in the path. Added to the rest it gives
// 620 ms between focus stopping and the hero matching.
//
// 600 and not 400 since 19/09: MEASURED on the C9 after the scaled decode, the hero
// art coming from the network arrived in 405-415 ms — fifteen milliseconds AFTER the
// deadline. The neutral placeholder came in for one frame and the art over it: the
// person saw a flash at every focus. With 600 the same art comes straight in, and the
// "truly slow network" case keeps switching to the placeholder.
#define NV_HERO_WAIT_MS     600
#define NV_HERO_DOT           9.0f
#define NV_HERO_DOT_GAP      14.0f

// Typography (px at 1080p)
// tvOS typographic scale at 1080p (1pt = 1px). The weights come from the file:
// the TV only has Light and Regular of the LG font, so bold is synthetic.
#define NV_FT_TITLE1    76
// 56 and not the 57 of the tvOS scale: today this style only serves
// `.library-page-title` and the empty-state titles of search and library,
// and the three measure 56 on the web. The title page header of the Apple app,
// which was the owner of the 57, no longer exists in the port.
#define NV_FT_TITLE2    56
#define NV_FT_TITLE3    48
#define NV_FT_HEADLINE   38
// The small bodies stay BELOW the tvOS table on purpose. The official scale
// assumes SF Pro, and Inter Display — used in the interface — is
// visibly wider: at the same size, the same sentence took 336px against
// 225px in the device capture. Keeping the official numbers would leave each card's
// text mass half again larger than the original's. The titles stay at the
// official values, where the measure matched (cap 40 against 41).
#define NV_FT_BODY       25
#define NV_FT_CALLOUT    28
#define NV_FT_CAPTION    22
#define NV_FT_CAPTION2   21
#define NV_FT_MINI       15   // rating badge (icon, not text)
// PLAYER bodies. They do not come from the tvOS scale: they come from the web app, which is the
// reference for this variant. The values are resolved for 1920x1080, which is
// where the app runs — in CSS they are min(2.92vw,56px) and min(1.67vw,32px), and the
// TV always lands on the cap. 56 does not become TITULO2 (57) nor 32 HEADLINE (38)
// because the difference shows: the subtitle at 38 pushes the progress bar
// out of the place the web reserves for it.
// The web's .home-row-title: 26px, weight 600. The native one used HEADLINE (38), and that
// is what made the row title invade the card right below it.
// 33 and not 26. MEASURED comparing the SAME string ("Top 100 Today - Filme")
// present in both captures: ink width 258 px in ours against 329 in the
// reference, height 25.2 against 32.0 — ratio 1.27 on both axes. 26 x 1.27 =
// 33. The 26 came from the web's `.home-row-title`; the web and the TCL diverge here and the
// TCL rules, being the device.
#define NV_FT_ROW_TITLE 33
// .home-modern-hero-secondary: 18/600 in the logged-in session.
// The web has 18/21/22 here. A step larger since 1.7: these are the spotlight's
// own details and at 3 m they read smaller than the row titles below them.
#define NV_FT_HERO_SEC   20
#define NV_FT_HERO_META  23   // weight 500
#define NV_FT_HERO_SIN   25   // weight 400
// DETAIL screen, measured in the running web app (getBoundingClientRect and
// getComputedStyle over .series-detail-shell), not read from the stylesheet.
#define NV_FT_DET_BUTTON  25   // .series-primary-btn (peso 600)
#define NV_FT_DET_META   25   // .series-detail-support e .detail-meta-row
#define NV_FT_DET_SIN    26   // .series-detail-description
#define NV_FT_DET_META2  23   // .detail-meta-row.secondary
#define NV_FT_PLR_TITLE 56   // .player-title
#define NV_FT_PLR_BODY  32   // .player-subtitle e .player-time-label
// Top corner of the player. The clock and the "Termina as" come from the ATV block
// (components.css:15282), already converted to the 1920 canvas; the
// parental guide is not redone there and keeps the 22 from the base rule.
#define NV_FT_PG_CLOCK 26   // .player-clock
#define NV_FT_PG_END     20   // .player-ends-at
#define NV_FT_PG_LABEL  22   // .player-parental-label
#define NV_FT_PG_GRAV    22   // .player-parental-severity
// OFFICIAL leading of each style. Using the height SDL_ttf returns
// is not the same thing: it varies with the accents on the line, so a
// paragraph ends up with irregular line-by-line spacing.
#define NV_LD_TITLE1    96
#define NV_LD_TITLE2    72
#define NV_LD_TITLE3    56
#define NV_LD_HEADLINE   46
#define NV_LD_CALLOUT    36
#define NV_LD_BODY       32
#define NV_LD_CAPTION    29
#define NV_LD_CAPTION2   30

// FOCUS RING, in pixels, for the WHOLE app. MEASURED on the reference: 4 px
// solid pure white, no ramp, outside the element's box. It applies to
// home card, episode card, detail button and keyboard key — a single
// number. NV_DETW_RING was already 4 and was only applied in the detail.
#define NV_RING_FOCUS      4.0f

// Explicit usable area of the home: the rail may vary, but the text and the focus never
// touch the right safe area.
#define NV_HOME_SAFE_RIGHT    NV_LEGACY_CONTENT_RIGHT
#define NV_HOME_TEXT_GUTTER   24.0f

// RESTING BUTTON SURFACE (pill, menu item, chip, settings row):
// #303030, the reference's --focus-bg token, MEASURED on the TCL.
//
// THE NAME WENT STALE. Until 16/09/2026 this was the FOCUS color, with a ring in
// the accent color outside, and the note here called a "light pill with dark
// text" the wrong pattern. The owner, looking at the TV, decided the opposite: "buttons
// when selected should be white with black text, in the sidebar
// too, and you can remove the outline — it looks nicer as fill than as outline".
// So today: RESTING = this color; FOCUS = fill in the ACCENT COLOR
// (settings_accent, white by default) with dark text, NO ring. The focus
// ring stays only where filling is not possible: poster, card with art, text
// field.
//
// Whoever still draws a ring on a button is behind this decision.
#define NV_COLOR_FOCUS_R     0.188f
#define NV_COLOR_FOCUS_G     0.188f
#define NV_COLOR_FOCUS_B     0.188f

// Radii, as a fraction of the shorter side (the shader uses a normalized SDF)
#define NV_RADIUS_CARD     0.055f
#define NV_RADIUS_PILL     0.5f
#define NV_RADIUS_BADGE    0.18f

// Background: #0D0D0D. Here it was #252629, with the justification that "the
// near-black made the cards float in the void" — but the reference IS
// near-black: MEASURED #0D0D0D on the TCL home and #020202 on the scrolled home, and
// `--bg-color: #0D0D0D` in the web CSS. The two sources agree.
//
// It is not cosmetic. With #252629 the placeholder of a card with no art (#242429) was
// at a distance of (1,2,0) from the background — contrast 1.0:1, that is, INVISIBLE. The
// posters "that did not show up" did show up: as rectangles of the exact color of the
// background. See NV_COR_ESQUELETO right below.
//
// IT IS NO LONGER CONSTANT, and that is on purpose: with the "Dinâmica imersiva" theme
// (live_color.h) the background gets a breath of the hue of the art on stage, and THIS is the
// point through which all screens paint it — main.c's glClear, the full-screen gfx_color
// calls and, through gfx.c's uFundo uniform, the ramps of the featured item and the
// detail, which dissolve the art INTO this color. Outside immersive the vector is worth
// exactly 0.051, the usual number. Do not use these three in a static
// initializer: they are read per frame.
extern float nv_color_bg_live[3];   // live_color.c
#define NV_COLOR_BG_R   (nv_color_bg_live[0])
#define NV_COLOR_BG_G   (nv_color_bg_live[1])
#define NV_COLOR_BG_B   (nv_color_bg_live[2])

// Surface of a CARD WITH NO ART (#2C2C2C). MEASURED on the reference, which draws it
// solid in the card's exact box while the image has not arrived — luminance ~22x
// that of the background, impossible not to see. It is what makes "loading" read as loading
// instead of as broken.
#define NV_COLOR_SKELETON_R 0.173f
#define NV_COLOR_SKELETON_G 0.173f
#define NV_COLOR_SKELETON_B 0.173f

// Focus: 1.05-1.10x scale in the HIG. We use 1.09 on the card.
// Focus scale DERIVED from the official Top Shelf tables, which publish
// focused and unfocused size: 2:3 poster and square grow ~14%, 16:9 card
// grows ~9%. I used 9% for everything, which left the poster undersized.
#define NV_FOCUS_SCALE   0.09f    // cards 16:9
#define NV_FOCUS_SCALE_P 0.14f    // posters 2:3 e circulos
// The focused item also RISES, not just grows: on tvOS it lifts toward the
// viewer and the shadow falls below. Without the offset, scale and shadow
// together read as "the image swelled", not as "this item came forward".
#define NV_FOCUS_LIFT      8.0f
// Shadow of the focused item. Numbers from third-party reimplementations of the
// tvOS effect (Apple does not publish theirs): radius 25px, offset 16px down,
// black at 30%. The vertical offset matters more than it seems — a centered
// shadow reads as a halo, a dropped shadow reads as a lifted object.
#define NV_FOCUS_SHADOW   25.0f
#define NV_SHADOW_DY     16.0f
#define NV_SHADOW_ALPHA   0.30f

// Springs: stiffness used in anim_spring(). ~250-350ms to settle, no overshoot.
// Gaining focus is faster than losing it: an asymmetry Apple declares in the HIG
// ("focusing animations should be prominent, unfocusing subtler"). With the same
// stiffness in both directions the navigation gets a uniform weight that does not
// exist on the device.
// FOCUS RING — MEASURED on the reference: it does not fade, it JUMPS.
//
// I tracked the focused card's white edge frame by frame. In the first frame
// drawn after the key (16-49 ms) the ring is already on the new card at full
// white, and the web app's stylesheet declares 120 ms `ease` for focus/border. The 13.0 /
// 8.5 that were here gave 230 ms and 350 ms to 95% — double and triple.
// 25.0 closes 95% in 120 ms, which is the measure. The focus/unfocus asymmetry that was
// here came from the tvOS HIG, not from this interface: on the reference both sides
// take the same time, and with different times there is a moment with TWO
// rings on screen, which the reference never shows.
#define NV_SPRING_FOCUS     25.0f    // entrando no foco  (95% em 120ms)
#define NV_SPRING_BLUR  25.0f    // leaving it       (same timing: see above)
#define NV_SPRING_SCROLL    8.0f
// How long the title page waits, settled and at the top, before swapping the
// art for the muted trailer (trailer.h). Time to read the title and the synopsis.
#define NV_TRAILER_WAIT_MS 2500
// Deadline for the title page's automatic trailer to produce `playing` before
// the page gives up on the source and tries the next one (Apple -> YouTube). Measured
// on the Tizen 10 emulator: the media playlist of an Apple variant plays in
// 1.1 to 3.2 s; the whole master took 10.5 s. 8 s covers the good worst case with
// room for a TV's network without waiting forever.
#define NV_TRAILER_PREPARES_MS 8000
// On the home's featured item Apple gets a short window before the YouTube
// fallback. Waiting four seconds made the hero look stuck on the Samsung;
// the total window below stays finite so that the rotation never depends on
// the network.
#define NV_TRAILER_HERO_WAIT_MS 1200
// Trailer in the expanded poster: wait after the poster has fully opened
// (the opening itself already waited for the focus to rest).
#define NV_TRAILER_POSTER_WAIT_MS 600
#define NV_TRAILER_HERO_MAX_WAIT_MS 3200
// After creating the element, we hold the card while it prepares. If the
// network/browser does not produce `playing` within that deadline, the art comes back and the carousel
// can move on to the next title. 5000 and not 3500: on the Tizen 10 emulator the
// 1916 px Apple variant gave `playing` at 3.3 s and the C only saw the state
// 0.7 s later (+4.0 s of trailer_open) — with 3.5 s the hero gave up on the Apple
// that was already arriving and fell to YouTube, which fails on the TV (#82/#86).
#define NV_TRAILER_HERO_PREPARES_MS 5000
// Each source gets its own preparation deadline. The cap is explicit:
// resolution (3.2 s) + Apple (5 s) + YouTube (5 s) = 13.2 s, even if
// Apple fails at the last instant of the window and the fallback needs to prepare.
#define NV_TRAILER_HERO_MAX_TOTAL_WAIT_MS (NV_TRAILER_HERO_MAX_WAIT_MS + 2 * NV_TRAILER_HERO_PREPARES_MS)
// The trailer zoom became a setting ("Proporção do trailer", settings_trailer_zoom).
// Frequency (rad/s) of the 2nd-order spring that scrolls the home's rows. It takes the
// k of the TAIL measured in the reference's slide (~12.5 /s); 11.5 is the value that
// makes the whole curve match, because in this spring the tail is only half of the fit:
// p(t)=1-(1+wt)e^-wt crosses the half at 1.678/w = 146 ms with w=11.5, and the measured
// was ~145 ms. See anim_spring2() in anim.h for why the spring was swapped.
#define NV_SPRING2_SCROLL  11.5f
#define NV_SPRING_SCREEN      9.0f
// Opening of the detail's sections PAGE. MEASURED in the web app's stylesheet:
// `.series-detail-shell.detail-scrolled .series-detail-backdrop` goes to
// `opacity: 0.15` in 0.8s cubic-bezier(0.4, 0, 0.2, 1). exp(-3.8*0.8) = 0.05,
// that is 95% of the way in 800ms. With NV_SPRING_SCREEN (9.0) the spring settles in
// ~330ms and the art fades in a blink, which is less than half the web's time.
#define NV_SPRING_PAGE    3.8f

// Detail screen: a CARD of the art covering almost everything, with the home showing through
// the frame. The card's flight uses NV_SPRING_SCREEN, slower than the focus one on
// purpose: a screen change is a bigger movement, and at the focus stiffness it would become a cut.
// Measured in the Apple app's video: the central card takes ~88% of the width and
// ~94% of the height. The SIDE margin is large on purpose — it is through it that the neighboring
// cards show up, ~95px on each side. With a small margin the card
// becomes full screen and the slide stops looking like a card swap: it looks like a swap
// of movie frames, which was exactly what the owner saw in the first version.
// MEASURED by homography rectification of a device frame (the TV screen
// mapped to exactly 1920x1080; validation: the card's center landed at 957 of
// 960 expected). Card 1674x?? with side margin 120 and top 38 — and it
// has NO bottom margin: it is cut off by the bottom of the screen.
// ---------------------------------------------------------------------------
// DETAIL screen — FULL-BLEED layout of the web app.
//
// Everything MEASURED in the web app running at 1920x1080, with the title "The Whisper Man"
// open (getBoundingClientRect). What existed here before — a card with a
// 120px frame, a carousel of neighbors, three zoom levels — is the Apple TV
// app's pattern, not this variant's. The web has no card: it has the backdrop
// covering 1920x1080 at (0,0), the horizontal vignette on top, and ONE column of
// content anchored at the bottom.
//
//   .detail-hero-section   padding 0 96 32 72, justify-content: flex-end
//   .series-detail-logo    261x104 at (72, 445)   [fixed height 104, max-w 710]
//   .series-detail-actions 1752x108 at (72, 589), padding 6, gap 24
//     .series-primary-btn  298x96  at (78, 595)  radius 64, font 25/600
//                          side padding 48, icon-text gap 16, icon 36
//     .series-circle-btn   84x84   at (439|586|734, 601)  radius 999, bg #222
//   .series-detail-support 1040x36  at (72, 727)  font 25/400 rgb(179,179,179)
//   .series-detail-descr.  1040x117 at (72, 787)  font 26/400 white, lh 39
//   .detail-meta-stack     1752x120 at (72, 928)  gap 16
//     .detail-meta-row     y=928 h=49, font 25/400 rgb(179,179,179);
//                          genres on the left, YEAR pushed to the right (1824)
//     .detail-meta-row.sec y=1003 h=45, font 23/400 WHITE; duration and country
//
// The spaces between blocks (30, 24, 24) are CSS margins and not layout
// leftovers: with a shorter synopsis the web shrinks from the bottom, because the column is
// flex-end. That is why here too the stacking goes FROM BOTTOM TO TOP.
#define NV_DETW_X          72.0f   // coluna de conteudo
#define NV_DETW_DIR      1824.0f   // borda direita util (1920 - 96)
#define NV_DETW_BASE     1048.0f   // bottom of the block (1080 - 32 of padding)
// 104x710 was what was MEASURED in the web app (.series-detail-logo 261x104 at 72,445), but
// that measure came from a narrow window. On the 1920 screen the title art
// ended up taking a quarter of the width and the owner pointed it out side by side with
// his reference, where it takes more than two thirds. 200x1000 doubles the size
// without letting the logo dominate the text column that comes below.
//
// DELIBERATE DIVERGENCE from the web's measure, not an oversight.
#define NV_DETW_LOGO_H    200.0f
#define NV_DETW_LOGO_MAXW 1000.0f
#define NV_DETW_LOGO_GAP   40.0f   // bottom of the logo to the top of the actions row
#define NV_DETW_ACTIONS_H   108.0f   // includes the focus ring's 6px of padding
#define NV_DETW_BTN_H      96.0f
#define NV_DETW_BTN_PADX   48.0f
// 34 and not the 16 that the flex `gap` declares. MEASURED in both states: the icon
// starts at 126 and the label at 196, and the icon is 36 wide — leaving 34. The
// stylesheet lies here, as it did on the player's title body.
#define NV_DETW_BTN_GAPI   34.0f   // icone -> rotulo
#define NV_DETW_BTN_ICON  36.0f
#define NV_DETW_CIRC       84.0f
// The buttons stay in FLOW, with 63px between one and the next. The positions
// x=439/586/734 that were here are not constants: they are what the calculation gives
// when the label is "Reproduzir" and there is no secondary button. Measured on two
// different screens (Whisper Man logged out, Silo logged in): in both the gap between
// neighboring buttons is 63, and the primary changes width with the label — "Retomar
// T2E3" gives 334 in place of 298, and everything to the right moves along.
#define NV_DETW_BTN_GAP    63.0f
#define NV_DETW_RING        4.0f   // box-shadow 0 0 0 4px #fff do item focado
#define NV_DETW_GAP_ACTIONS  30.0f   // acoes -> "Diretor:"
#define NV_DETW_GAP_SUP    24.0f   // "Diretor:" -> sinopse
#define NV_DETW_GAP_SIN    24.0f   // sinopse -> pilha de meta
#define NV_DETW_TEXT_W  1040.0f   // width of the synopsis and the support line
#define NV_DETW_LD_SUP     36.0f   // line-height of the support line
#define NV_DETW_LD_SIN     39.0f   // synopsis line-height
#define NV_DETW_SIN_LINES    3    // 117 / 39
#define NV_DETW_META_GAP   26.0f   // gap 16 + margin-top 10 of the second line
// Resume line, only when the title has progress. MEASURED in the logged-in session
// (Silo, 45%): 1720x37 at (72,633), font 22.66/400 rgba(255,255,255,0.82),
// between the actions row and the support line.
#define NV_DETW_RESUME_H    37.0f
#define NV_DETW_GAP_RESUME  22.0f   // acoes -> retomada (633 - 611)
#define NV_DETW_LD_META    35.0f
#define NV_DETW_LD_META2   31.0f
#define NV_DETW_META_SEP   24.0f   // flex gap, on both sides of the dot

// ---------------------------------------------------------------------------
// SEARCH screen — MEASURED in the running web app (owner's profile, 1920x1080).
//
// The port had a 6x7 GRID KEYBOARD on the left and a results grid
// on the right. The web has no keyboard at all: it has a wide text field at the top
// (the TV's system opens its keyboard) and the results come in horizontal
// ROWS, one per addon catalog, with a title and the origin below it.
//
//   .search-header        y=22  h=110, padding 0 104
//     .search-discover-btn 110x110 at (104,22)  bg #222, border 1px #333, radius 22
//     .search-voice-btn    110x110 at (262,22)  -> step 158 (gap 48)
//     .search-input-field  1396x110 at (420,22) bg #222, radius 22, 34/500,
//                          padding 0 32; focused: border #f5f5f5 and
//                          box-shadow 0 0 0 2px rgba(245,245,245,.22)
//   .search-empty-state   y=148 h=400, centered: icon 136 at y=220.5,
//                          title 56/600 at y=378.5, support 24/400 at y=446.7
//   .search-results-row   title 48/600 lh 51.84; subtitle 20/400 rgb(179)
//                          with margin-top 4; track 88.3 below the title
//     .search-result-card  248 wide, poster 248x372 radius 22 border 2px
//                          name 28/500 lh 33.6 (margin-top 8)
//                          date 20/400 rgb(179) (margin-top 4)
//                          horizontal step 280 (248 + 32)
//   step between rows 562.4
#define NV_SEARCH_HEAD_Y     22.0f
#define NV_SEARCH_HEAD_H    110.0f
#define NV_SEARCH_BTN       110.0f
#define NV_SEARCH_BTN_GAP    48.0f
#define NV_SEARCH_BTN_ICON  54.0f
#define NV_SEARCH_RADIUS       22.0f
#define NV_SEARCH_FIELD_PADX 32.0f
#define NV_SEARCH_EMPTY_Y   148.0f
#define NV_SEARCH_EMPTY_ICO 136.0f
#define NV_SEARCH_EMPTY_TITLE 378.5f
#define NV_SEARCH_EMPTY_SUB 446.7f
#define NV_SEARCH_ROW_SUB    55.8f   // top of the title -> top of the subtitle
#define NV_SEARCH_ROW_RAIL 92.3f   // top of the title -> top of the cards
#define NV_SEARCH_ROW_STEP 562.4f
#define NV_SEARCH_CARD_W    248.0f
#define NV_SEARCH_CARD_STEP 280.0f
#define NV_SEARCH_POSTER_H  372.0f
#define NV_SEARCH_NAME_GAP    8.0f
#define NV_SEARCH_DATA_GAP    4.0f

// ---------------------------------------------------------------------------
// LIBRARY screen — MEASURED in the running web app.
//
// The port had three centered tabs ("Minha Lista", "Comprados", "Generos") and
// a 6-column grid of 212. The web has: a title on the left with an origin badge on the
// right, TWO mode pills ("Salvos" / "Nuvem") and TWO wide pickers
// ("Tipo" and "Ordenar"), and only then the grid.
//
//   .library-main       padding 48 96 64 -> content at x=96, y=48, width 1728
//   .library-page-title 56/600, letter-spacing 1px, at (96,48)
//   .library-page-source 28/500 rgb(128,128,128) ls 4px, right-aligned (1824)
//   .library-view-mode-row y=136 h=56, gap 16: pills 150x56 radius 999,
//                        14/24 padding, 21/400; chosen bg #303030 border
//                        2px #fff; the others bg #222 border 2px #333
//   .library-picker-row  y=212 h=110: two pickers 840x110 at x=96 and x=984,
//                        radius 36, padding 18/28; focused bg #303030 border 1px
//                        #fff, the others bg #222 border 1px rgba(255,255,255,.1)
//     .library-picker-title 19/500 rgb(128,128,128) ls 0.45 lh 24
//     .library-picker-value 30/500 white ls 0.3 lh 40, margin-top 4
//   .library-empty-state y=354, padding-top 38, gap 18: title 46/500 lh 49.68,
//                        support 28/400 rgb(179,179,179) lh 35
//   .library-grid       6 columns of 268 (auto-fill over a minimum of 252 in 1728,
//                        with 24 of gutter), poster 2:3 = 268x402 radius 24 with
//                        a 4px border INSIDE, title 32/500 lh 1.18 at 16 from the
//                        poster; row step 487.8 (455.8 + 32)
// The top menu floats over the screens: reserve 90 px above the web layout.
#define NV_BIB_X            96.0f
#define NV_BIB_Y           138.0f
#define NV_BIB_W          1728.0f
#define NV_BIB_DIR        1824.0f
#define NV_BIB_MODE_Y      226.0f
#define NV_BIB_MODE_W      150.0f
#define NV_BIB_MODE_H       56.0f
#define NV_BIB_MODE_STEP  182.0f
#define NV_BIB_PICK_Y      302.0f
#define NV_BIB_PICK_W      840.0f
#define NV_BIB_PICK_H      110.0f
#define NV_BIB_PICK_STEP  888.0f
#define NV_BIB_PICK_RADIUS    36.0f
#define NV_BIB_PICK_PADX    28.0f
#define NV_BIB_PICK_PADY    18.0f
#define NV_BIB_EMPTY_Y     354.0f
#define NV_BIB_GRADE_Y     354.0f
#define NV_BIB_COLUMNS         6
#define NV_BIB_CARD_W      268.0f
#define NV_BIB_CARD_GAP     24.0f
#define NV_BIB_POSTER_H    402.0f
#define NV_BIB_POSTER_BORDER  4.0f
#define NV_BIB_TITLE_GAP      16.0f
#define NV_BIB_LINE_STEP 487.8f
// `.library-grid-card.focused { transform: scale(1.02) }` with origin at the top —
// it is the ONLY focus scale left on any screen of this app, and it is the web's:
// the others were from the tvOS Top Shelf tables and were removed.
#define NV_BIB_FOCUS_SCALE  0.02f

#define NV_DET_MARGIN_X  120.0f
#define NV_DET_MARGIN_Y   38.0f
#define NV_DET_PAD        44.0f   // measured: text 44px from the card's edge
#define NV_DET_BUTTON_H    70.0f   // medido: pilula 254x70, raio = h/2
#define NV_DET_BASE      163.0f   // measured: end of the button to the bottom of the screen
// Height of the title logo. Matches the ink height measured on the reference
// (cap 83px), with room for the descenders.
#define NV_LOGO_H        104.0f
#define NV_LOGO_MAX_W    620.0f
// In the page header the logo appears smaller than on the card — there it is
// the screen's label, not the protagonist.
#define NV_LOGO_CAB_H     62.0f
#define NV_LOGO_CAB_MAX_W 420.0f
// Logo inside the home's featured card, at the size of the unfocused card. It grows
// along with the card, otherwise the title "peels off" the art when gaining focus.
#define NV_LOGO_CARD_H    54.0f
// How much the art LAGS inside the frame during the slide, as a fraction of
// texture. 0 = art glued to the frame (looks like a single panorama passing);
// 0.12 = the window runs over it and the art nearly stays — the effect of the
// fairground cutout board where the person puts their face and the picture changes.
#define NV_DET_PARALLAX  0.12f
// How much the art grows when it becomes the stretched page's background, and how much it darkens.
// The two together are what turn it from a photo into a field of color.
#define NV_DET_ZOOM_BG  1.35f
#define NV_DET_DARK_BG 0.62f
// Mipmap level sampled in the page background: the higher, the blurrier.
// Measured: in the page background NO structure smaller than ~250px survives — it is
// practically a gradient of blotches. Bias 5.5 preserved too much detail.
#define NV_BLUR_STEP       2.4f   // Gaussian step, in texels of the target
// Memory cap for textures. The TV has a quota, and real art is large:
// a 1920x1080 backdrop takes 8 MB once decoded.
// 72 MB was the cap set after a "double free" — but that blowup came from
// the cache HAVING NO cap at all (it went past 104 MB and kept growing), not from 96 being
// too much. With the dynamic catalog it is ~48 titles x 2 images, and at 72 the cache
// lived pressed against the limit (measured: 70.7 MB with 46 textures), evicting and
// downgrading nonstop — 12 to 15 janks per second during navigation.
//
//
// THIS IS THE DEFAULT when the device's RAM cannot be read (Mac without /proc,
// Tizen without navigator.deviceMemory). With a reading, the number is decided at
// startup (budgetMB in tex_cache.c: 48/64/96/128/192 MB by MemTotal
// band on LG; 64/96/128 by deviceMemory on Tizen), because a 2016 webOS 3 and a
// 3 GB C3 do not fit under the same cap. MEASURED on the C9 on 16/09/2026: the home needs 40-47
// hot textures, 44-50 MB; at 96 MB each focus brought an 8.3 MB hero and
// evicted twelve posters. Tizen stays at 96 because there the heap is fixed at 256
// MiB and the disk cache is RAM (see tex_cache.c).
#define NV_TEX_BUDGET_MB 96
// Sections of the title page.
#define NV_TAB_W          236.0f   // medido
#define NV_TAB_H           63.0f   // medido; capsule (raio = h/2)
#define NV_TAB_PITCH      277.0f   // medido: texto a texto
// Measured: thumbnail 410x228, text BELOW it, bottom of the thumbnail to the label
// "EPISODIO n" 18px, and from the end of the text to the next header 143px.
#define NV_EP_H           512.0f   // miniatura + rotulo + titulo + 5 linhas + data
#define NV_EP_THUMB_GAP    18.0f
#define NV_AVATAR         168.0f
// Tracking: on tvOS it is SLIGHTLY POSITIVE on small bodies (+0.4px) and
// practically zero on large titles — the opposite of the reflex to tighten
// titles that comes from web design. The page header is the exception: it is
// uppercase and spaced on purpose, and you can see it in the device photo.
#define NV_TRACKING_CAB     9.0f   // measured against the device capture
// Vertical spacings MEASURED on the expanded page.
// 64 and not 84: the measured value (84) is where the INK of the capitals starts, and the
// text drawing starts from the top of the line box, some 20px above that.
#define NV_PG_TOP         64.0f
#define NV_PG_TITLE_TABS     82.0f   // bottom of the title to the top of the tabs
#define NV_PG_SEC_CARDS    22.0f   // section header to the top of the cards
#define NV_PG_BETWEEN_SEC   143.0f   // end of a section to the header of the next
#define NV_WHERE_W         420.0f
#define NV_WHERE_H         106.0f
#define NV_ABOUT_H        150.0f
#define NV_DET_GAP        35.0f   // medido: gutter entre cartao e vizinho
// How much the card overshoots its final size before settling. Without this overshoot the
// opening looks like it "appears bigger"; with it, it looks like it comes forward.
#define NV_DET_OVERFLOW   0.035f

// --- ONE PICTURE, ONE ROW (2.0) ----------------------------------------------
// Home, the title page and Yours share these: the logo stands on NV_ONE_LOGO_BASE,
// the texts go down from NV_ONE_TEXT_Y and the row in focus starts at NV_ONE_TOP.
//
// CARD SIZE (2.0.4, Settings > Home): what the cards grow by (settings_one_lift),
// the row, the texts and the logo go up by, so all three pages stay in step.
float settings_one_lift(void);
#define NV_ONE_TOP      (640.0f - settings_one_lift())   // the row's title
#define NV_ONE_HEAD      60.0f   // title + margin to the cards (they start at 700)
#define NV_ONE_CARD_H   (276.0f + settings_one_lift())   // ceiling: below it go the caption and the next row's name
#define NV_ONE_PITCH    (398.0f + settings_one_lift())   // from one row's title to the next one's (1038)
#define NV_ONE_LOGO_H   (settings_one_lift() < 35.0f ? 206.0f : 241.0f - settings_one_lift())   // clear of the top bar
#define NV_ONE_LOGO_W   620.0f
#define NV_ONE_LOGO_BASE (366.0f - settings_one_lift())
#define NV_ONE_TEXT_Y   (392.0f - settings_one_lift())
#define NV_ONE_SIN_W    820.0f
#define NV_ONE_LD_SIN    37

#endif
