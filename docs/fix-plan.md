# Fix plan for D110 to D179

Written 22 December 2026 for the owner, and checked again against the original code the same day. **Built so far: Q21; wave 1 with its questions (1, 2, 8, 10, 11, 13, 16, 17 and 18), gated and pushed on 23 December; wave 2 with its questions (3, 4, 5, 14 and 15) and wave 3 with question 6, both gated and pushed on 23 December. SA-14 (question 9) followed the same day: gate `sa14` passed, pushed. Nothing approved is left to build.** The owner heard D154 (AdLib explosions) and approved it the same day, so it is on by default. Test evidence is in [bugs.md](bugs.md); counts, trials and the Mac comparison
are in [gameplay-audit.md](gameplay-audit.md).

Every entry has the same six lines:

- **Issue:** what goes wrong.
- **Why:** why to fix it, or not.
- **How:** what would be changed.
- **Doubt:** how it might not be a bug, or how the fix might be the wrong one.
- **Effect:** what you will notice in the game afterwards.
- **Where:** the code addresses, for whoever builds it.

| Part | Entries | Recommendation |
|---|---|---|
| [Wave 1](#wave-1-combat-and-detection): combat and detection | 14, Q21 (also logged as D144) included | Fix all. Built 23 December |
| [Wave 2](#wave-2-flight-navigation-and-displays): flight, navigation, displays | 16 | Fix all. Built 23 December |
| [Wave 3](#wave-3-scoring-screens-start-up-and-sound): scoring, screens, start-up, sound | 14 | Fix all. Built 23 December |
| [Owner decisions](#owner-decisions) | 18 | 16 fix, 2 leave |
| [Left alone](#left-alone) | everything else that was found | Listed in full |

D145 is left out: it cannot happen in play.

**The owner's answers (22-23 Dec).** Approved: all three waves (without D171, which the owner doubted on 23 December and is now under Left alone), and questions 1 to 6, 8, 9 (on by default), 14, and the friendly half of 11, with 7 and 12 left alone. D169 to D172 were added on 23 December: the owner found that this plan had
kept them behind one vague line, and asked for them to be fixed. The same day the owner asked for everything that can detect at any range to be fixed, so D170 now covers all of those cases. **On 23 December the owner also approved 10, 11 in full, 13, 15, 16, 17, and all of 18 except the Mainstay's range and the weapon ratings**. Those two are left as they are unless the owner says otherwise.

**The second check** confirmed every bug. It changed how 23 of the fixes are to be made, moved D117 and D118 to the owner decisions (question 13),
and changed the advice in questions 1 and 4. Scripts: `private/detection1222/recheck/`.

**Could a patch explain them?** No. All four DOS releases, 473.01 to 473.04, have been compared. Every gameplay fault was there in the first one, and no combat, scoring or
weapon number was ever changed. Only D138 differs: 473.02 fixed it, and the later START and END lost the fix again. Details: [other-versions.md](other-versions.md#dos-releases-47301-to-47304).

**Changes difficulty:** D110, D112 and question 13 (on Elite) most; D111, D121, D123, D124, D131, D169, D170 and questions 1, 2, 3, 5, 8, 9, 10, 14, 16 and 17 somewhat.

## Rules for every fix

1. **Change the faulty instruction, not the routine around it.** Reuse the game's own calculation wherever a correct one exists.
2. **Every fix has its own ID and switch**, on in normal play, off with `--fixes original`. The original code and old replays stay exact.
3. **Prefer no new state.** Where a fix must remember something, it is kept per machine, like D34's records, and cleared when the program restarts.
4. **Proof per fix:** fails before, passes after, using the scripts that proved the bug; a control where nothing may change; both engines agree;
   off is identical to today.
5. **Look at the neighbours.** Fixes that share a routine are built and tested together, on and off in every combination.
6. **Three waves, one full gate each.** Each wave is replayed on recorded flights, with countermeasures and without.

## Wave 1: combat and detection

### Q21 (D144). The bomb bracket is the wrong width in a steep bank

- **Issue.** Above 45 degrees of bank the game skips the calculation the bracket's width needs. Our shipped fix holds the last value, but another display uses the same memory in between, so it holds the wrong number: 80 pixels where 20 is right. With no fix it is 120.
- **Why.** Our own fix is wrong and already in the released game. That is why it goes first.
- **How.** Let the game run its own impact calculation at any bank, and skip only the drawing that is meant to be hidden when banked. The held value goes away. **Built 23 December:** in `strike` the bracket is 20 pixels wide at 44 and at 51 degrees.
- **Doubt.** Small. No version shows the intended width in a steep bank. But the impact calculation uses height, pitch and heading and never bank, so the width is right at any bank.
- **Effect.** The bracket has the correct width in steep turns. This replaces the owner's choice of 25 October to keep the previous width.
- **Where.** VGAME `AD81`-`ADD8`, drawing skipped from there to `AE43`, `AE9F`.

### D111. Enemy radar scanning breaks down after 36 minutes

- **Issue.** The frame counter is read as a signed number. Past 32,767 it looks negative, and 11 of the 12 aircraft slots stop scanning for you. The same fault wipes map data: whole mountains vanished and sea was drawn as land. In normal play it starts after about 36 minutes, or 18 in accelerated time, and lasts as long again.
- **Why.** Long missions become much easier and can look broken. The fuel code reads the same counter correctly.
- **How.** Read the counter as unsigned in both places, and in the radio-beacon label, which has a harmless version of the fault. The other places that read it are safe.
- **Doubt.** None.
- **Effect.** Enemy aircraft stay alert in long missions, and the map no longer loses mountains or land.
- **Where.** VGAME `627F`, `47D9`-`47DC`, `B012`.

### D110. Expired flares and chaff keep working

- **Issue.** When a flare or chaff burns out, its timer stops but its record stays. Missiles look only at the record, so it goes on fooling them until the slot is reused. The map hides it, so you cannot see why.
- **Why.** The map treats it as gone, the manual says missiles resume seeking, and the Mac clears it.
- **How.** Clear the record when its timer reaches zero.
- **Doubt.** None.
- **Effect.** Countermeasures get weaker than DOS players are used to. With this and separate timers (question 2), hits went from 2 to 8 in about 115 launches. Without countermeasures nothing changes, and the decoy is not affected, because missiles never look at it.
- **Where.** VGAME `4738`-`4775`. Built with questions 1 and 2.

### D112. Infrared missile generations are swapped

- **Issue.** First-generation heat-seekers (AA-2, SA-N-5) should need to see your tail. Second-generation ones (such as AA-8, SA-13 and the heat-seeking AA-10) should work from any side. The seeker has them the wrong way round.
- **Why.** The manual states the rule, and each missile's page repeats it: the AA-2 "locks onto tail exhaust", the AA-8 has "all-aspect lock on". The game's own jammer code treats the two generations correctly.
- **How.** Test for the other generation. One comparison changes. The AIM-9W and SA-9 carry the wrong generation in the game's data, so they need question 16 as well, or this fix would make them worse.
- **Doubt.** Little. The Mac has the same fault, but the manual and the game's own jammer code both contradict it.
- **Effect.** Difficulty moves both ways: older missiles can be avoided by turning, newer ones become dangerous head-on. In trials the total barely moved (51 hits to 53).
- **Where.** VGAME `72B0`.

### D113. The gear penalty depends on unrelated switches

- **Issue.** In the Lockheed aircraft, lowered gear should make you easier to detect. The game checks a whole word of switches, so flaps, brakes, jammers, an open bay or the landing display cancel the penalty.
- **Why.** The gear key and gear lamp check only the gear switch.
- **How.** Check only the gear switch.
- **Doubt.** None.
- **Effect.** You are slightly easier to detect with the gear down. No recorded flight would have ended differently.
- **Where.** VGAME `4566`.

### D114. A target exactly behind counts as ahead

- **Issue.** One angle, exactly 180 degrees, cannot be made positive in the game's arithmetic and passes tests for "nearly straight ahead". Radar, launches and missile seekers accept it, a photo taken facing directly away counts, and you survive ejecting exactly upside down. The second check found two more: a missile exactly head-on counts as seeing your tail, and weapons, refused beyond 67 degrees of roll, can be released at exactly 180.
- **Why.** Directly behind is not ahead. The developers handled this very value themselves in three other places.
- **How.** Correct it in each test that asks a direction question. The shared absolute-value routine stays as it is: about 100 places use it, drawing among them.
- **Doubt.** None.
- **Effect.** Almost never noticed: it takes one exact angle in 65,536.
- **Where.** VGAME `561A`, `647E`, `65DB`, `7286`, `72C7`, `7670`, `CD04`, `A66A`. `5B6A` has a harmless one. Handled by the developers at `3068`, `C050`, `C56B`. Not `EE0C`.

### D115. A very distant radar can lock you instantly

- **Issue.** A multiplication overflows. On Elite, an F-5 or MiG-21 about 495 km away can get a huge return instead of none.
- **Why.** A radar with a 40 km range cannot see 495 km.
- **How.** Keep the full result of the multiplication before scaling it.
- **Doubt.** None.
- **Effect.** A far-off radar can no longer lock you at once on Elite. Rare: never seen in 18 recorded flights.
- **Where.** VGAME `5582`.

### D116. Ground radars can go quiet after a long calm

- **Issue.** A countdown between ground scans has no floor. After about 36 minutes without any radar return it wraps to a large number and blocks ground scans.
- **Why.** It is a countdown and should stop once it has run out.
- **How.** Stop it one step below zero. Zero itself still blocks scans and has its own meaning, so the floor must not be zero.
- **Doubt.** None.
- **Effect.** Practically nothing. The longest calm in 18 recorded flights was 456 updates, and the fault takes 32,770.
- **Where.** VGAME `5286`, tested at `5138`; zero is used at `504B` and `50A6`.

### D121. Countermeasures are used up with nothing released

- **Issue.** Flares and chaff share three slots, and the decoy has one. Press again while they are busy and you lose a round and hear the sound, but nothing is released.
- **Why.** You should not pay for something that did not happen.
- **How.** Look for a free slot first. If there is none, keep the round and stay silent.
- **Doubt.** None about a full set of slots. A round lost to a *damaged* dispenser may be deliberate, so that stays.
- **Effect.** You keep more rounds, which softens D110 and question 1 a little.
- **Where.** VGAME `4640`, `4657`-`4697`.

### D123. A fifth weapon in flight is wasted

- **Issue.** Only four of your weapons can fly at once. Release a fifth and it is taken from the bay and logged, but never launched, with no message.
- **Why.** The same reason as D121.
- **How.** Look for a free slot before taking the weapon. If there is none, nothing happens. The extra fuel tank goes through the same code but is not launched, so it must not need a free slot.
- **Doubt.** None.
- **Effect.** You no longer lose a weapon by releasing a fifth too soon, and the debriefing no longer lists a release that never happened. Rare.
- **Where.** VGAME `76ED`-`7735`.

### D131. Aircraft fly to a place that does not exist

- **Issue.** When an aircraft picks somewhere to patrol, the choice can land one past the end of the list. That entry is empty, so it heads for the corner of the map. The most common bug of all: 53 of the owner's 91 flights.
- **Why.** An empty entry is not a destination.
- **How.** If the pick is the empty entry, treat it as the game already treats an unsuitable site: try again. All other choices stay exactly as they are.
- **Doubt.** None.
- **Effect.** A few more enemy aircraft stay where you might meet them.
- **Where.** VGAME `5969`-`5974`, the game's own "try again" at `5960`; empty entry = `[C0E0]`.

### D169. Friendly aircraft give you away to the enemy

- **Issue.** A friendly aircraft that sees you raises the enemy's alarm. In Vietnam one passing A-10 took the alarm from zero and put 15 enemy sites on guard. All 16 cases in the recorded flights were friendly F-15s, A-10s and F-18s.
- **Why.** Friends do not report you. Friendly ground sites never scan you at all; the aircraft code lacks that rule.
- **How.** Give friendly aircraft the ground sites' rule: they do not detect you. As built, they are told by type: the game gives F-18s, F-15s and A-10s to friendly traffic only.
- **Doubt.** None for friendly aircraft. Neutral ones are question 11.
- **Effect.** Flying near a friendly base or carrier no longer alerts the enemy.
- **Where.** VGAME `63F2`; types 8, 10, 21 and 28, chosen at `3E85`-`3FC2`. The ground rule is at `5172`.

### D170. You can be detected with no radar signal at all

- **Issue.** The game adds a radar's signal to your own visibility (EMV) and says "detected" when the sum passes 100. It never asks whether there is any signal. So once your EMV alone passes 100, you are detected by things that cannot see you:

  | Who detects you | How far |
  |---|---|
  | An aircraft without a radar: neutral C-5, the mission's target aircraft, friendly traffic | Any distance |
  | Any radar, while you fly over one of 20 map squares, mostly mountains, where the game sets radar strength to zero to hide you (12 in Central Europe, 7 at the North Cape, 1 in Cuba) | Any distance. In a test all 21 radar sites of a Central Europe mission saw you at once |
  | Any ordinary radar | Past its listed range. At EMV 120 a head-on SA-5 radar on Regular reaches 691 km instead of 350 |
  | A fighter whose radar points away from you | Within or just past its range |

- **Why.** The manual's rule is an overlap of two bars: "If an incoming signal overlaps your EMV bar, it has detected you" (p. 49). No signal means no bar. The EMV bar also stops at 99, and at exactly 100 every radar reaches exactly its listed range.
- **How.** No signal, no detection. One test in front of the sum, in the aircraft code, the ground code and the check that ends accelerated time. One exception: a neutral or target aircraft without a radar can still see you within the game's own visual range, 8 km by day and 4 km at night, because the manual (p. 95) says aircraft that come close identify you by eye. Friendly aircraft never detect you (D169).
- **Doubt.** Little. Every version adds the two numbers this way, but the manual, the capped bar and the listed ranges all agree with each other and not with it.
- **Effect.** Nothing changes while your EMV is 100 or less, which is nearly always: it was above 100 in 0.6% of the frames of 18 test flights, always with the bay open. High up, with the bay open, the jammer on or in a steep turn, distant radars stop seeing you.
- **Where.** VGAME `6504` (fails to `66CD`), `53D1` (fails to `5566`), `5678`; visual range as at `6559`-`6565`. Our fix Q13a sets the range to "unknown" for aircraft without a radar, so the visual range must be worked out here.

### D172. Some enemy fighters can never take off

- **Issue.** The mission generator picks a base for each fighter at random and tries up to 21 times. Then it keeps the last pick, even a missile site or a base already taken. That fighter never appears.
- **Why.** The checks say what a proper base is. Running out of tries should not turn a missile site into one.
- **How.** When the tries run out, take the next proper base in the list. If there is none, keep the pick as now. All other missions stay exactly as they are.
- **Doubt.** Small. The limit on tries is deliberate, to avoid an endless loop, and the new search always ends.
- **Effect.** A few missions get the fighter they were meant to have: 4.4% of simulated ones in Kuwait, 3.2% in Central Europe, 0.7% in Korea, 0.2% or less elsewhere.
- **Where.** START `4CDB`-`4D36`; a proper base has flag 1, not 0800h, and no aircraft yet.

## Wave 2: flight, navigation and displays

### D119. Home and End move the mission clock

- **Issue.** With the navigation display up, Home takes 60 seconds off the mission clock and End adds 60. Keypad 7 and 1 do the same, and they are also steering keys. Holding keypad 1 for a second added about 10 minutes.
- **Why.** The clock decides whether landings and drops are on time. In a test, 18 presses lost the credit for a landing.
- **How.** Ignore those keys there. Steering is unaffected.
- **Doubt.** Some. The keys look like a leftover test control, because the manual gives them no function, but that cannot be proven.
- **Effect.** The clock no longer jumps while you steer. You also lose a way to win back a missed deadline.
- **Where.** VGAME `D2CC`, `D2D4`.

### D120. The autopilot works only in the forward view

- **Issue.** The bearing to the next waypoint, and the step to the one after, are worked out while drawing the main HUD. Look sideways or outside and the jet flies on past the waypoint. With the small HUD it circles the first waypoint for ever.
- **Why.** The same autopilot should fly the same way whatever you look at.
- **How.** The routine that works out the bearing runs in every view but leaves early when the main HUD is not drawn. Do the same calculation there, before it leaves. The small HUD goes through the same routine and needs it too. The game's damage test for the navigation system stays.
- **Doubt.** Small. The manual does not promise that waypoints step on by themselves, but the forward view already does it.
- **Effect.** The autopilot follows the waypoints in every view and with the small HUD.
- **Where.** VGAME `79BE` (called at `1BD1`), calculation `7F75`-`7FEC`, small HUD `8079`, `[C0A4]`, `[2EAE]`.

### D124. Cannon rounds are judged at the last explosion

- **Issue.** While an explosion is on screen, your rounds are judged at its position, not where they landed. Strafing anywhere can finish a target you had only damaged, and rounds on the next target are lost for about a second.
- **Why.** A round should count where it lands.
- **How.** Judge each round at its own position. If it destroys something, the explosion moves there, as now. If not, the explosion on screen keeps its place.
- **Doubt.** None.
- **Effect.** Strafing gets more honest in both directions: no more lucky kills, and no more lost rounds.
- **Where.** VGAME `A101`-`A13A`, finish at `A1D9`. Shares code with D159 and Q12.

### D159. A gun hit moves your designated target

- **Issue.** If you have designated a building that is not on the target list, a cannon round hitting another building silently changes the designation.
- **Why.** Bombs do not do this, and you did not ask for it.
- **How.** Put your designation back after the round has been judged, unless your own designated building was the one hit.
- **Doubt.** None.
- **Effect.** Your designated target stays designated. Rare.
- **Where.** VGAME `A135`, `B850`, `A1D9`; record 0 at `B2D0`-`B2DC` and `[3D96]`.

### D126. The carrier catapult works in mid-air

- **Issue.** Over a carrier's deck area at any height, retracting the brakes at full throttle sets your speed to 50 knots. At 3,000 feet a jet doing 487 knots dropped to 57.
- **Why.** It is a catapult, so you must be on it.
- **How.** Also require the jet to be on the deck. A normal launch is tested as the control.
- **Doubt.** None.
- **Effect.** No more sudden loss of speed when you fly over a carrier. Carrier launches stay as they are.
- **Where.** VGAME `2025`-`2033`.

### D128. The carrier glide slope reverses below 128 feet

- **Issue.** Below deck height the landing bar jumps to the bottom, telling a pilot who is already too low to descend.
- **Why.** It is a sign error, and dangerous advice.
- **How.** Keep the sign, but only on the carrier path. Land runways share the next step, and there a height above 32,768 feet is valid without a sign.
- **Doubt.** None. The Mac has the same fault.
- **Effect.** Below deck height the landing bar tells you to climb.
- **Where.** VGAME `97FA`-`97FE`, then `9811`.

### D130. The autopilot can settle 4,096 feet too low

- **Issue.** If the jet sinks more than 2,048 feet below its set height, the sum overflows. The autopilot dives and levels off 4,096 feet low. The same happens the other way round when it is far above.
- **Why.** It should climb back to the height you set, and near the ground this could kill you.
- **How.** Work the whole sum out with room to spare, climb rate included, and then apply the game's own limits. Limiting only the height difference is not enough, because the climb rate can still make it overflow.
- **Doubt.** None.
- **Effect.** The autopilot climbs back to the height you set.
- **Where.** VGAME `2285`-`229D`, climb rate `[98F6]`, limits EC00h to 0C00h.

### D132. The fuel projection is too hopeful

- **Issue.** The map's fuel estimate leaves out part of the burn. At 50% throttle it predicts 60 where 96 is used, and at 30% it predicts none.
- **Why.** You plan your return with it.
- **How.** Use the real burn formula in the estimate: throttle squared / 1000, plus 2, plus any leak, four times per 8-second map step. At zero throttle only the leak counts, as in D142.
- **Doubt.** None.
- **Effect.** The estimate becomes less generous at low throttle. Real fuel use does not change.
- **Where.** VGAME `90BD`-`90E9`, burn at `2519`-`2551`. The product needs 32 bits. Shares a display with D143.

### D133. Laser-guided bombs lock on targets behind you

- **Issue.** The "is it ahead?" test reads an old value when the target is out of view. Fly past a target and LOCK stays lit, but bombs released then miss.
- **Why.** The display promises a hit that cannot happen. The Maverick refuses such a lock.
- **How.** Light LOCK only when the target is within 22.5 degrees of the nose, using the bearing the routine has just worked out. That is the limit the bomb's own steering uses. The range test just before it reads the same old value, so it gets the real distance.
- **Doubt.** None about the fault. The limit was measured on 22 December: bombs released 22 degrees off reach the target and 23 degrees off do not, left or right, at 250 to 550 knots, 4,000 to 20,000 feet and 2.5 to 10 km. The range fault was seen too: from 20,000 feet a target 40 degrees to the side was locked at 11 km, where one straight ahead was refused.
- **Effect.** Only the LOCK sign changes. The bomb steers by itself with or without it. LOCK can still light when you are too close to hit; that is not part of this fault.
- **Where.** VGAME `A3B2`-`A3F1`, bearing `[952E]`, distance `[952A]`, old value `[DEBE]`; steering limit 1000h at `7286`.

### D141. Parked jets can stand at the wrong height

- **Issue.** Parked jets take their ground height from the field nearest *you*, not their own. With a carrier nearest, jets on land float at deck height.
- **Why.** They are parked on their own field.
- **How.** Look up the jet's own field. Checked beside the parked-jet fixes D105 and D106.
- **Doubt.** None.
- **Effect.** Parked jets always stand on their own ground.
- **Where.** VGAME `6152`. The jet's own field is in its record (word at `C16A`+36 x number), checked in two flights.

### D142. Closing the throttle stops a fuel leak

- **Issue.** With the throttle at zero the whole fuel step is skipped, leak included. A holed tank stops leaking.
- **Why.** The leak does not depend on the engine.
- **How.** At zero throttle, still take off the leak. D132 must agree with it.
- **Doubt.** None.
- **Effect.** A holed tank keeps leaking with the throttle closed. That removes a trick for saving fuel in a damaged jet.
- **Where.** VGAME `252A`-`2551`.

### D143. The fuel bar reads full when fuel is nearly gone

- **Issue.** On the map's fuel bar, a very large shortage is mistaken for a wrapped number and drawn as full. It also happens with a full tank: on a long route at 83 and 105 knots the bar showed that no fuel would be used, and at 203 knots it correctly ran out.
- **Why.** It is wrong at the moment it matters most.
- **How.** Stop the running total at empty while the legs are being added up. The bar then never sees a shortage. The shared limiter is not touched, because other code relies on it.
- **Doubt.** None.
- **Effect.** The bar shows empty when the fuel will not last.
- **Where.** VGAME `91ED`; limiter `C67A`, called at `928B`.

### D146. The supply message checks only one station

- **Issue.** "Drop supplies now" looks only at whether the first weapon station holds something. A Maverick there brings up the message, and supplies on another station do not.
- **Why.** The message should mean that you have supplies to drop.
- **How.** Look for the supply load on every station, by its type and not just by a count.
- **Doubt.** None.
- **Effect.** The message appears only when you have supplies to drop. Nothing else changes.
- **Where.** VGAME `B083`. Supplies are store type 18.

### D155. The fourth missile has no camera view

- **Issue.** Your weapons use four slots, but the camera accepts only three of them. Two tests are wrong, not one.
- **Why.** It is an off-by-one error.
- **How.** Accept the fourth slot in both.
- **Doubt.** None.
- **Effect.** The fourth missile gets its camera picture. You need four of your weapons in the air to notice.
- **Where.** VGAME `A81B`-`A820`, `B449`.

### D158. The waypoint clock runs past midnight

- **Issue.** On long night flights the waypoint display shows times such as 24:47 and 26:03.
- **Why.** Clocks go back to 00:00.
- **How.** Wrap the displayed time at 24 hours in both routines: the current time and the arrival times.
- **Doubt.** None.
- **Effect.** Times after midnight read 00:47 instead of 24:47. Display only.
- **Where.** VGAME `92CD`-`9319` (arrival), `9335`-`9381` (current time).

### D162. A parachute can appear in the wrong place

- **Issue.** When you shoot down an aircraft, its parachute is drawn by a distance test that wraps every 8 km. A far-away one can appear large in front of you.
- **Why.** Something 8 km away is not close by.
- **How.** Use the full distance for this one object. The full north-south distance is wrong in the original by a fixed amount (one zero too many in a number), so it is corrected first. Without that the parachute would never be drawn, which is the mistake our old Q11 made with every aircraft and missile.
- **Doubt.** None.
- **Effect.** A distant parachute no longer looks close. Near ones look as before.
- **Where.** VGAME `9E43`, `BB0D`; the wrong number is at `BB50`-`BB53`, 1000000h where 100000h is meant.

## Wave 3: scoring, screens, start-up and sound

### D134. Destroying a building marks its copies

- **Issue.** Map tiles share one list of buildings. Destroy one and its copies elsewhere are marked too. Hitting a copy later is logged as the wrong type and changes a number in an aircraft's record.
- **Why.** A copy elsewhere is still an ordinary building, and a hit should not touch an aircraft.
- **How.** Ignore the "destroyed" mark when counting and logging a hit. Keep it where the game asks whether the building is already destroyed. The two related effects are tested first and handled separately.
- **Doubt.** None about the count. Two related effects are known from the code only: the satellite map may stop drawing the copies, and the choice of wreck uses the same marked type.
- **Effect.** Hits on a copy are logged correctly and no longer touch an aircraft's record.
- **Where.** VGAME `74D0`, `74D6`, `B8E7`; not `792E`. Wreck choice `74E5`-`7527`, map `13F1`. Must cover D34's extra records.

### D137. The world screen saves your old choices

- **Issue.** Choose a theatre, tension and mission type, quit before flying, and your choices are lost. The game saves the pilot list before updating it.
- **Why.** The save there has no other purpose.
- **How.** Copy the new choices into the list just before that save. This writes the roster file, so the saved file is compared byte by byte: only the three choices may change.
- **Doubt.** None.
- **Effect.** Your theatre, tension and mission type are remembered after you quit.
- **Where.** START `5DFE`, `7272`.

### D140. Some unauthorised targets are not counted

- **Issue.** In a cold war, hit certain ground targets you were not cleared for and the game takes points off, as it should, but the debriefing never says why. The target is also missing from its total of ground targets destroyed.
- **Why.** The code for other ground targets counts them.
- **How.** Count the target when there is a penalty, not when there is none.
- **Doubt.** None.
- **Effect.** The debriefing names every unauthorised target and counts it in the total. The points you lose are the same as now.
- **Where.** END `324A`, counter `[6D88]`; matching code `3495`-`349F`.

### D147. A very long flight can wrongly earn the Medal of Honor

- **Issue.** The event log holds 255 entries. If it fills, the end-of-flight entry is lost, a negative score is never reset to 0, and the award code reads it as enormous.
- **Why.** A bad flight should not earn the highest medal.
- **How.** Count a negative rating as 0 at the one place where the final rating is worked out. The medal, the best rating and the career total then all get 0.
- **Doubt.** None.
- **Effect.** A bad flight of more than two hours no longer earns the medal. D12 already fixes the best-rating half.
- **Where.** END `0429` (the final call to `3021`). Not inside `3021`, which also works out partial scores.

### D150. Alt+Q then N garbles the debriefing

- **Issue.** If you answer No to the quit question, the next report text is printed over the old.
- **Why.** The screen should be as you left it.
- **How.** Restore the page state after No.
- **Doubt.** None.
- **Effect.** The report stays readable after you answer No.
- **Where.** END `2197`, `3E61`.

### D151. The last box on the briefing map ignores clicks

- **Issue.** The click search stops one box early.
- **Why.** It is an off-by-one error. The Mac checks every box.
- **How.** Include the last box.
- **Doubt.** None.
- **Effect.** The last box can be clicked. You may never notice: the last site had no box in all 8 recorded briefings.
- **Where.** START `0FF7`-`0FFF`.

### D156. The quiz can leave out the right answer

- **Issue.** The aircraft quiz hides two of 20 names. If they are neighbours, a counting slip can drop the last name, and about 1 quiz in 190 cannot be answered.
- **Why.** A quiz must be answerable. The Mac handles this case correctly.
- **How.** Check again after skipping a name, as the Mac does.
- **Doubt.** None.
- **Effect.** Every quiz can be answered. It matters only with the QUIZ option on.
- **Where.** START `057E`.

### D135. The logo hangs near half past the hour

- **Issue.** The opening logo uses half of the PC's clock value. Once an hour, near half past, that half changes sign and the logo never ends. The keyboard does nothing.
- **Why.** A hang at start-up is never intended.
- **How.** Compare elapsed time in a way that wrapping cannot upset. Reading the full clock instead would only move the hang to midnight.
- **Doubt.** None.
- **Effect.** The game starts at any time of day. The logo lasts as long as before.
- **Where.** MPS_LOGO `0006:026B`, `0045:0062`.

### D165. The briefing and debriefing hang just before midnight

- **Issue.** A short wait during a fade never ends if it starts in the last fifth of a second before midnight. The second check found the same wait in the program that shows the menus and briefing. It hung there in both flights tested.
- **Why.** The same kind of fault as D135.
- **How.** The same cure: measure elapsed time, allowing for midnight.
- **Doubt.** None.
- **Effect.** No hang around midnight. Very rare.
- **Where.** START `31AD`, END `1708`.

### D136. Shift can leave the keyboard stick stuck

- **Issue.** Let go of a steering key while Shift is down and the game never notices. The jet keeps turning until you tap that key again.
- **Why.** The key is up, so the stick should centre.
- **How.** Act on key releases even while Shift is down. Presses with Shift stay ignored, as now. The handler reads every key, so all Shift combinations are tested.
- **Doubt.** None.
- **Effect.** The jet stops turning when you let go of the key, with or without Shift.
- **Where.** VGAME `1132:006C`.

### D138. Unplugging the joystick ends the menus

- **Issue.** If the joystick stops answering, START and END divide by a bad number and crash. The game then goes straight into the flight.
- **Why.** A missing joystick should not end the program.
- **How.** Use MicroProse's own repair: version 473.02 changed one instruction in all three programs, and ours kept it only in the flight. Put it back in START and END.
- **Doubt.** None. The makers fixed this themselves.
- **Effect.** The menus keep running when a joystick is unplugged. Until it answers again they read it as pushed fully to one corner, as the flight already does.
- **Where.** `JNS` becomes `JA` at START `84C7` and END `4433` (one byte each, 79h to 77h). Same kind as Q4.

### D152. An MT-32 sound sends bad data

- **Issue.** One sound bends its pitch without a limit and sends values the MT-32 can take for commands.
- **Why.** MIDI data must stay between 0 and 7Fh.
- **How.** Limit the value, as Q16 does for volume. The recorded output is compared, and nothing else may change.
- **Doubt.** None.
- **Effect.** That one sound plays cleanly. Roland only.
- **Where.** RSOUND `023E:036E`-`0374`, values from `04B9`. Same three instructions as Q16, which already covers the other two places.

### D153. The MT-32 landing music leaves notes hanging

- **Issue.** The tune plays six-note chords, but the driver remembers only four notes to end for each instrument. The other two overwrite the bass's, so five notes hang in each 11-second round: two bass notes for 11 seconds, three others for up to 4.5.
- **Why.** Every note should end.
- **How.** Remember all six. The two extra notes must be stored outside the driver, so this is one of the few fixes that adds state.
- **Doubt.** That it is a fault: none, the data has a rest there and the AdLib version stops at the same place. The owner first found the fixed chord a little abrupt, then heard no difference between the original, the fix and every note as written (23 December), so it stays on.
- **Effect.** Those five notes end with their chord. One other chord still rings on (D179, left alone). Roland only.
- **Where.** RSOUND `023E:0002`.

### D154. AdLib explosions always sound the same

- **Issue.** The driver has several explosion variations but always picks the same one, because its random choice reads a fixed value.
- **Why.** The variations are there, and the same driver picks at random for two related sounds.
- **How.** Use the driver's own random routine, as those two sounds do. This one is heard, so the owner got recordings of all eight variations first, and approved it on 23 December.
- **Doubt.** None.
- **Effect.** AdLib explosions vary. The other sounds stay the same.
- **Where.** ASOUND `01B6:0876`, `085F`; random routine `03C4`, used at `064D` and `0670`.

## Owner decisions

The original intent, or the effect on the game, is less clear here. What is approved and what is open is listed at the top.

### 1 (D122). A flare or chaff behind a missile destroys it. Recommendation: fix, the gentle way

- **Issue.** One routine asks "can this missile see its target?" for you and for your flares and chaff. If the thing checked is far behind the missile, the missile is deleted. That suits you as the target, but a flare or chaff behind the missile triggers it too, even one dropped before the launch.
- **Why.** A missile should not be destroyed by something it never followed. It looks like a side effect of sharing the routine.
- **How.** Delete the missile only if it had really been following that flare or chaff. A missile that flies past the flare it was chasing is still lost, as now. A fuller fix would never delete it, so it would look for you again. The gentle fix has to remember which flare or chaff each missile followed, so it adds a little state.
- **Doubt.** Some. Losing a missile that flies past your flare may be deliberate. The gentle fix keeps that and removes only the clear fault.
- **Effect.** Missiles get a little more dangerous. Hits per 115 launches with countermeasures: 2 today, 8 with D110, 6 with D110 and the gentle fix, 16 with D110 and the full fix. 6 and 8 are too close to tell apart. Without countermeasures nothing changes.
- **Where.** VGAME `7291`-`72A8`, called from `71A7`. The memory is cleared at each launch and each time a flare or chaff slot is reused.

### 2 (D110, second half). Only one countermeasure counts down at a time. Recommendation: fix

- **Issue.** The countdown stops at the first active item, so flares and chaff wait their turn. A running decoy freezes them for up to 56 seconds.
- **Why.** Each item has its own timer, which is pointless if only one runs.
- **How.** Let the loop go on through all four.
- **Doubt.** Some. The Mac programmers edited this routine and kept it.
- **Effect.** Flares and chaff run out sooner when several are active. This is included in the figures for D110.
- **Where.** VGAME `4757`-`4775`.

### 3 (D127). Stalls depend on the frame rate. Recommendation: fix

- **Issue.** Below stall speed the nose drops a fixed amount per update: 14 degrees a second at 5 updates, 26 at 9, 44 at our 15.
- **Why.** The other rates are scaled for the frame rate. This one was missed.
- **How.** Scale it to match 8 updates a second, about 23 degrees.
- **Doubt.** None about the missed scaling. The reference speed is a choice, because the code gives none.
- **Effect.** Stalls get gentler than today, about half as fast.
- **Where.** VGAME `2977`-`2980`.

### 4 (D129). The wait after parking is missing. Recommendation: fix, 2 seconds

- **Issue.** After "Safe Landing" the flight should go on for a moment, the same on any PC. The formula works the wrong way round, so on fast machines that moment is gone. In normal play the message and the end come one frame apart, within about a second of stopping.
- **Why.** You never get to read the message or see that you have parked.
- **How.** End the flight 2 seconds after the message.
- **Doubt.** None that the wait is missing. Its length is a choice, because the code does not show the intended time. Two seconds is what the original's formula gives at 8 updates a second, the same reference speed as question 3; at 5 updates it gives about 6 seconds. An earlier version of this plan said 6 seconds for 8 updates, which was wrong.
- **Effect.** The flight ends 2 seconds later, so you can read the message.
- **Where.** VGAME `4240`-`4268`.

### 5 (D125). You can fly through mountains in outside views. Recommendation: fix

- **Issue.** The game notices a mountain only when the camera is inside it. In outside views the camera is not the jet, so the game ignores the result and checks nothing else. The jet passes through.
- **Why.** You crash into the same mountain from the cockpit, and the game tries to stop missiles and other aircraft there too. The owner doubts that it was intended (22 Dec), and the evidence agrees: skipping the camera's result was deliberate, letting the jet through was not.
- **How.** In outside views, run the cockpit's own check a second time with the camera at your jet, draw nothing, and keep only its answer. The rest stays as in the cockpit: a crash, or a 500-foot lift in the easier flight mode. The cockpit views are not touched.
- **Doubt.** Little. Tested at 19,882 positions in 12 flights, from outside views and at every heading, pitch and bank, it gave the cockpit's answer every time. It covers mountains and buildings alike. Hitting another aircraft works the same way but was not tested separately. An earlier idea, the check the game uses for other aircraft, was dropped because it misses many mountains (question 14).
- **Effect.** Mountains stop you in every view. A chase camera clipping a hill cannot crash you, because only the jet's position counts.
- **Where.** VGAME `42E5`; the scene pass `03CE` up to `04B1`, with everything it writes put back. It took under 1 ms a frame in the test.

### 6 (D148, D157). The Purple Heart page can be skipped. Recommendation: fix

- **Issue.** The game remembers one award to show. A points medal overwrites the Purple Heart, and a promotion clears it. The pilot's record is right.
- **Why.** You earned it and are never told.
- **How.** Remember that it was earned, and show its existing page before the other award. Every mix of awards is tested.
- **Doubt.** Some. The promotion case clears it on purpose, perhaps to keep the debriefing short.
- **Effect.** You see the Purple Heart page whenever you earned it, so some debriefings get one page longer.
- **Where.** END `2476`, `2A01`, `22DA`-`22DD`, `[643A]`.

### 7 (D149). A captured pilot is promoted on mission 99. Recommendation: leave

- **Issue.** Capture normally delays a promotion, but not at one rank with exactly 99 missions.
- **Why.** Someone wrote that exact case, probably because there is no later mission to wait for.
- **How.** If wanted: remove the exception.
- **Doubt.** Large. The exception was written on purpose.
- **Effect.** If fixed: that pilot could never get the promotion.
- **Where.** END `2B85`-`2B91`.

### 8 (D163). The Rockeyes' ratings are swapped. Recommendation: fix

- **Issue.** The plain Rockeye has the ratings the manual gives the laser-guided Rockeye II, and the other way round. In tests it destroyed targets 25% further from where it landed.
- **Why.** Each row is exactly the other's in the manual, and the rest of the bomb and missile table follows the manual closely.
- **How.** Exchange the two rows of numbers. The briefing program has its own copy, used to choose your default weapons, so both are changed.
- **Doubt.** Little. The first DOS release, every later one and the Mac have the same table, so it is an old mistake and not a later change. The manual's weapon pages and the F-19 manual of 1988 agree with the manual's table.
- **Effect.** The plain Rockeye gets weaker, the guided one stronger. The plain one keeps its purpose: it needs no laser lock, you fly low and straight over the target, and you are clear when it lands. It still rates 4, "usually effective", against most targets. Today it is both the easier and the stronger bomb, so the guided one has no point.
- **Where.** VGAME data `3898 + 16 x 7` and `+ 16 x 11`; START data `1D86 + 16 x 7` and `+ 16 x 11`.

### 9 (SA-14). Infantry missiles never fire. Approved: fix, on by default

- **Issue.** A finished routine launches shoulder-fired missiles over enemy troops, but nothing calls it. The manual (pp. 33, 81, 82) describes these ambushes and the briefing map boxes the areas.
- **Do the boxes match?** Yes. The briefing draws, and the flight would use, the same grid of 32 km squares. The original draws only the first few boxes; our Q19 fix draws them all. In flight nothing marks the troops: there is nobody to see, track or bomb. You would only see "SA-14 fired" and the missile, launched from a random point in your square.
- **Why.** The missile code has a special exception for the launcher number this routine uses, so the feature was finished. The owner chose to have it on by default (23 Dec). It has its own switch like every fix.
- **How.** Call the original routine once per game second. It already limits itself to one try every 16 seconds, in marked areas.
- **Doubt.** Some. It may have been cut on purpose, and it looks untuned: the launch point must be 4 km away on Elite, 8 on Veteran, 12 on Regular and 16 on Green, while the missile flies only about 7 km, so most shots reach you only when you fly towards them. It is a restored feature, not a repair, so it is built last.
- **Effect.** Enemy troops can fire at you, a threat no DOS player has met. The game gets harder over enemy ground forces, but only by day, because the routine checks for darkness itself, and never on Green, because no square stays marked there. In test flights with every square marked, 13% of launches hit on Veteran and Elite and none on Regular. A launch 4 to 8 km straight ahead hit 8 of 8 times, and 0 of 12 times once a flare was dropped at 1 to 3 km. Without D112 it can only hit from behind.
- **Where.** VGAME `5737`; launcher number set at `5828`, exception at `71D3`.

### 10 (D168, D174). Missiles and their launchers. Approved: fix both halves

- **Issue.** A missile more than 8 km away checks whether its launcher still tracks you and flies straight if not. Two things are wrong. Destroying the launcher never clears its tracking mark, so a radar missile keeps following you (D174). And missiles that guide themselves get the same check (D168).
- **Which missiles guide themselves?** All heat-seekers, and the radar AA-10, which "has its own radar in the nose" and homes "independent of launching aircraft" (manual pp. 140, 147). All 29 enemy missile types were compared with the manual's tables on 23 December: the split between heat and radar is right for all 28 it lists (the heat-seeking AA-9 is missing from it). An earlier version of this entry had missed the AA-10.
- **Why.** The manual says a radar missile needs continued tracking (p. 79), that "the missile guides itself" for heat-seekers (p. 81), and "fire-and-forget" on their pages (p. 145).
- **How.** Treat a destroyed site or aircraft as a launcher that no longer tracks you, and leave heat-seekers and the AA-10 out of the check. The halves ship together, so that destroying a launcher never stops a missile that does not need it.
- **Doubt.** Some. Every version does it.
- **Effect.** It cuts both ways. Destroying the launcher becomes a real defence against radar missiles, but a distant heat-seeker or AA-10 keeps coming when its launcher loses you. Within 8 km nothing changes. How often it matters was not measured.
- **Where.** VGAME `71C8`-`7204`; destroyed flags 80h (site) and 20h (aircraft). The radar AA-10 is weapon 21; it shares seeker kind 3 with the SA-10, SA-12 and SA-N-6, which do need their launcher.

### 11 (D169N). Neutral aircraft raise the enemy alarm. Approved: fix

- **Issue.** Friendly aircraft are settled: they no longer detect you (D169). How far a neutral aircraft can see you is settled too: 8 km by day, 4 km at night (D170). What is left is what happens then: a neutral C-5 that sees you raises the enemy's alarm.
- **Why.** Neutral ground sites can detect you too, but they are kept from alerting the enemy (`541A`). Aircraft lack that rule.
- **How.** A neutral aircraft still detects you and you are still warned, as the manual says (p. 95: neutrals are friendly, "avoid detection by them"). Only the enemy's alarm is left out.
- **Doubt.** Some. The manual does not say what a neutral does after seeing you.
- **Effect.** Being seen by a neutral transport no longer puts enemy sites on guard.
- **Where.** VGAME `654F`, field flag 0100h.

### 12 (D139, D160, D161, D164, D166). Faults that cannot matter in this app. Recommendation: leave

- **Issue.** D139: START and END crash on a monochrome VGA monitor. D160: a missing game file leaves the timer connected. D161: the logo hangs if the chosen sound card is absent. D164: Ctrl+Break points at old memory after quitting to DOS. D166: speech across midnight sets the PC's date back a day.
- **Why.** The app provides the display and sound card, closes with the game and never sets your clock. Only a damaged installation could meet D160.
- **How.** If wanted: each is a small clean-up.
- **Doubt.** None that they are faults.
- **Effect.** If fixed: you would see no difference, and every added fix carries some risk.
- **Where.** START `8424`, END `4390`; MPS_LOGO `0006:0072`; END `3F62`; sound drivers `2734`.

### 13 (D117, D118, D178). Enemy cannon fire never hits. Approved: fix both

- **Issue.** Two faults hide each other. D117: enemy fighters fire tracers, but each is erased on the next frame, before it can reach you. All 23 enemy shots in the owner's flights and all 205 in scripted ones were lost. D118: hits are tested after the code that skips anything off screen, so a shot from behind cannot hurt you in the forward view, and your own shots miss if you look away.
- **Why.** Both faults are clear. The shot is given a speed and moved every frame, which is pointless for a single frame, and the code just above clears wreck smoke correctly. The manual gives enemy cannon a 3 km range. How close a shot must pass to do damage was deliberately set per opponent level.
- **How.** D117: clear a shot's slot only on the first of its four frames, as the smoke code does. D118: off screen, skip the drawing but still run the hit tests. They ship together, because D117 alone leaves you safe from behind, where fighters attack.
- **Doubt.** None about the faults. The doubt is how hard the game should get, because nobody has met this, on DOS or the Mac.
- **Effect.** Elite fighters become very dangerous at gun range, the others only a little. Measured with one fighter placed 1.5, 3 and 6 km behind, to the left and ahead, nine passes of 20 seconds, against a jet that does not evade:

  | Opponents | Shots | Hits |
  |---|---|---|
  | Green | 92 | 2 |
  | Regular | 66 | 2 |
  | Veteran | 65 | 3 |
  | Elite | 62 | 44 |

  A hit is a shot that does damage, and a shot can hit only once. Every shot is used up when it comes within 500 m. Damage needs 125 m on Green, 156 m on Regular, 250 m on Veteran and the full 500 m on Elite, which is why Elite jumps: only 2 of its 44 hits were inside the Veteran distance.

  **Added on 23 December, D178.** While building this I found a third fault that the first two had hidden: a fighter diving at you fires upwards, and one climbing at you fires downwards, because one instruction flips the sign of its pitch. With D117 and D118 alone only fighters at your own height can hit you. D178 leaves that instruction out. Below Elite a fighter flying itself still scored nothing in 24 passes; on Elite, one coming from 2,000 feet above went from 0 to 4 hits in 4 shots. It has its own switch. Details: [bugs.md](bugs.md#d178-enemy-cannon-rounds-go-the-wrong-way-up-or-down).

  **And one side effect, prevented.** Enemy rounds that reach the ground would have destroyed buildings and sites for you, up to completing your mission. D117 now makes them raise dust and nothing else, as in the original, where they never got that far.

  A second flight gave the same within one hit. On Elite, one head-on pass from 6 km hits about 24 times in six seconds, and every hit can break up to four systems and add a fuel leak. At 8 updates a second, the pace of a 1991 PC, Elite is much the same (39 of 49), so our frame rate is not the cause. In seven recorded flights at Regular there were 84 shots and no hits.
- **Other choices.** Only D118: Regular 2 hits, Elite 3 or 4, and your own shots count when you look away. Or both, with Elite limited to the Veteran distance, which would be our number and not the game's. Or leave both.
- **Where.** D117: VGAME `5876`, and `A12D` for the ground. D178: VGAME `5BA5`. D118: VGAME `A239`-`A245`, resuming at `9F9C`. Damage distance: 32 / (4 - level) cells.

### 14 (D167). Missiles and other aircraft miss mountains. Recommendation: fix

- **Issue.** The game has a mountain check for other aircraft and for all missiles, yours included. It skips the last object in each map square, some mountain types, and every mountain on the finer map levels. In Libya it sees none at all, in Vietnam about half.
- **Why.** The check is there to blow up missiles and make aircraft climb. The skipped last object is a plain counting slip. The other gaps may have been shortcuts for speed, so this is a question and not a clear fix.
- **How.** Use the same second pass as question 5 at the missile's or aircraft's position, counting mountains only.
- **Doubt.** Some, about the shortcuts. The smallest fix, one byte for the counting slip, leaves Libya and Vietnam as they are.
- **Effect.** Mountains protect you from missiles everywhere, and your own missiles can hit them too. It is not frequent: three enemy missiles flew through a mountain in the scripted flights. No launch site is inside a mountain, so none would blow up its own missile.
- **Where.** VGAME `1007` (`10B4`, `10BF`), called through `78FD` at `5E55` and `6CC6`.

### 15 (D173). A carrier lifts you onto its deck. Approved: fix

- **Issue.** Fly low towards a carrier, below deck height, and the jet jumps onto the deck in one frame. In a test at 39 feet above the sea it was at 128 feet a moment later and flew on.
- **Why.** You should hit the hull. The touchdown checks (gear, speed of descent) are skipped too, because they look only at jets coming from above.
- **How.** Let the deck hold the jet only if it was at deck height or higher the moment before. From below, the jet meets the hull, and the game's own collision check decides.
- **Doubt.** Some. It may have been left as a kindness to the player, and the hull check must be tested, because today it never gets the chance.
- **Tested, and changed (23 Dec).** The game has no hull check: its ships are not solid, so the jet flew through. The fix therefore gives the hull its shape itself ([bugs.md](bugs.md#d173-a-carrier-lifts-the-jet-onto-its-deck)). In the easier flight mode you are lifted 500 feet, as with a mountain.
- **Effect.** Coming in too low at a carrier becomes a crash instead of a free lift.
- **Where.** VGAME `4109` (`[C0CE]`), `2A98`-`2AAC`, `2AFA`.

### 16 (D175). The AIM-9W and SA-9 have the wrong heat-seeker generation. Approved: fix, with D112

- **Issue.** The manual lists the enemy Sidewinder and the SA-9 as first generation (pp. 140, 141): they need your tail and are easily jammed. The game's data has them as second generation.
- **Why.** D112 corrects the rule for each generation. With this data left as it is, D112 would let Iran's Sidewinders hit you head-on, which the manual says they cannot.
- **How.** Change the generation of those two missiles in the table. Of the other nine heat-seekers eight agree with the manual, and one, the heat-seeking AA-9, is not in it.
- **Doubt.** Some. It may have been a choice, but both would be wrong in the same direction.
- **Effect.** The tail-only rule stays for these two, as today. Your infrared jammer now works fully against them. In the one Gulf mission checked, five of Iran's seven fighters carry the AIM-9W.
- **Where.** VGAME data `33A0 + 18 x 32` and `+ 18 x 39`; START has its own copy.

### 17 (D176). The SA-2 turns far too well. Approved: fix

- **Issue.** The manual rates the SA-2's turning "very poor" on both pages that mention it (pp. 141, 157), the worst of all missiles. The game lets it turn as fast as the Rapier, which is rated "very good": 4 on a scale where the SA-5 ("poor") has 1.
- **Why.** The other surface missiles follow the manual's scale: poor 1, fair 2, good 3, very good 4, excellent 5. Only the SA-N-5 is also off, by one step. It looks as if "very" was read as "very good".
- **How.** Change that one number to 1, the lowest any missile has. "Very poor" would be 0, which means it cannot turn at all.
- **Doubt.** Some. It may have been raised on purpose, because the SA-2 is easy to jam and very common: it had the most sites in four of nine missions checked, one per theatre, and shares first place with the SA-5 over all nine.
- **Effect.** The game gets easier: an SA-2 can be out-turned, as the manual says. How much easier was not measured.
- **Where.** VGAME data `33A2 + 18 x 1`, used at `6AF1` and `6BB6`.

### 18 (D177, D177R). Other numbers that differ from the manual. Approved: the rows marked Fix

| Item | Game | Manual | Recommendation |
|---|---|---|---|
| Tu-95 "Bear" radar | None. It is the only Tu-95 in the aircraft table | "Very good long-range pulse radars" (p. 172) | **Fix (owner, 23 Dec, this radar included).** Give it the 200 km pulse radar the SA-11 already uses. It looks forward only, as the manual says of every enemy aircraft but the Mainstay (p. 88) |
| SA-12 range, and its radar | 125 km, 250 km, quality 5 | 150 km, 290 km, "good" (the game's 6) | **Fix (owner, 23 Dec).** The briefing's own copy of the table already has 150, 290 and 6, so the briefing map and the flight disagreed |
| SA-N-4 and SA-N-7 radars | Doppler, pulse | Pulse, Doppler | **Fix (owner, 23 Dec):** they look swapped |
| F-14 as a mission target (Persian Gulf) | No radar. The game swaps the usual MiG-29 target, which has one, for an F-14 entry without | "Excellent range, high quality Doppler radar" (p. 165) | **Fix (owner, 23 Dec).** Use the radar the other Iranian F-14s have, 80 km, forward only |
| IL-76 Mainstay radar | 200 km | "300+ mile" in two theatre pages (pp. 105, 134), no figure on its data page | Leave |
| Cannon ratings (how close a shell must land) | Lower than printed on seven kinds of target, higher on two (hangars 2, bunkers and nuclear sites 1, printed as useless), equal on radars | Chart, p. 139 | Leave: it differs both ways, so it is no slip like the Rockeyes |
| Fuel-air bomb ratings | Depots 6, oil 6, missiles 2, radars 2 | Useless against all four (chart, p. 139) | Leave: a fuel-air bomb that cannot hurt a fuel depot makes little sense |
| HARM, Harpoon, Penguin, Durandal ratings | 8, 8, 6, 8 | 6, 6, 4, 7 | Leave: from 4 up a missile always destroys what it hits, so only the Durandal's reach changes, by a seventh |

- **Aim.** An aircraft radar sees 69 degrees to each side of the nose (`6452`-`6484`) unless its flag 2 is set, as only the Mainstay's is. Both new radars keep that cone; tested by turning the aircraft through a full circle.
- **Nothing else lacks one.** The An-72 has "navigational only" (p. 172). Every missile site and armed ship in the nine worlds has a radar, and so do both long-range stations. The station the manual puts at Poltavka (Korea, p. 134) is not among the game's sites.
- **Doubt.** Some, for all of them. The manual gives the Tu-95 no range in figures. The only other enemy aircraft it calls "long-range" is the Mainstay, which has 200 km, and "very good" is one step below its "excellent". In real life the Bear-D's big radar was made to find ships, so leaving it out may have been deliberate; but the manual says its ratings cover air-to-air search radars only (p. 163).
- **Effect.** The SA-12 becomes more dangerous from far away. A pulse radar sees you best from the side and a Doppler radar head-on, so the two ship missiles swap places in that. A Tu-95 you are hunting can raise the alarm: on Regular at an EMV of 40, from about 70 km if your side faces it, and not at all if you point straight at it. The F-14 target is the other way round: 44 km nose-on, 12 km side-on. From behind neither sees you. A scan comes every 16 seconds and the alarm needs several, so on Regular you have about 30 to 65 seconds after the first.
- **Where.** VGAME data: missiles from `3394`, 18 bytes each; radars from `2EB6`, 14 bytes each; aircraft radar at `300C + 32 x type` (Tu-95 is type 15, the target F-14 type 12). START `4A94`-`4AA2` makes the F-14 swap. START has its own copy of the ranges and radar kinds (`1AB0`, `15CE`, `15D2`) for the briefing's map: only the two ship radars' kinds need correcting there, the SA-12 is already right. Neither aircraft carries missiles, so their radars can only raise the alarm. They stay unarmed (owner, 23 Dec): the mission's target aircraft is unarmed in all nine theatres.

## Left alone

Everything else that was found, so that nothing is hidden. Say so if you want any of these fixed.

| What | Why it is left |
|---|---|
| On Roland, a held chord followed by another chord is never ended (D179): three notes ring on for 5.5 seconds in each round of the landing music | It works like a sustain pedal, and ending them would make the tune drier. Recommended: leave it |
| An aircraft keeps what it had noticed of you while it is on the ground, so its next flight starts with the old value (D171, `66F8`, `[C18C]`) | Not a fault (owner, 23 Dec): pilots do not forget you by landing. In the air it would forget you in about two minutes. Seen in 2 of 54 take-offs, both friendly ones, which D169 already stops |
| In easier flight mode, or at height zero, touching something solid throws the jet up 500 feet (`431A`) | In easier mode it is a deliberate rescue. At height zero it was never reached: 9,468 positions around six airfields |
| With ground detail off, the target camera's horizon is off at extreme range, and its picture can wrap | Far beyond where you can see anything |
| A landing enemy jet flies level instead of down a slope | Barely visible |
| Thrust drops at once when you close the throttle, and speed settles up to 9 knots short | Too small to notice |
| One pixel can be wrong on a distant smoke trail or a clipped edge | Too small to notice |
| About one film in 2,500 has a single bad frame | Too rare |
| An engine sound message is cut short now and then on Roland | The next frame repairs it |
| Ground alarms are raised a second time only on Green and Regular when a site dies (`7586`) | Same in every version, intent unknown |
| Accelerated time can end early | Looks deliberate |
| The IL-76 carries missiles | The manual gives it weapon pylons |
| Turning ratings one step off for the SA-N-5, AA-7 and AA-10 | One step, no pattern |
| A failed quiz followed by a cancelled dialog keeps the old theatre | The quiz is off in this version |
| Limits no shipped file or mission reaches: a world with 501 points, a first base on a carrier, an unused scoring arm | Cannot happen |
| The HUD starts white at night and green by day; the manual says the reverse (`00F0`) | Left (26 Dec; of these the owner named only the spellings as worth fixing). Not clearly a fault: every version does it, one of them reworked the HUD's colours and kept it, and F4 changes the colour |
| Libya's strike training starts at Suda Bay, not on the carrier the manual describes (START `45B3`) | Left (26 Dec; of these the owner named only the spellings as worth fixing). The text comes from the F-19 manual of 1988. The Lockheed F-117A cannot use a carrier, and training has to work for it too |
| One hit in eight damages a system that does not exist (bit `80h` of `[3664]`, `761A`) | Left (26 Dec; of these the owner named only the spellings as worth fixing). An unfinished part of the game. An effect would be invented, and leaving the roll out would make every hit about 14% harsher |
| With the Lockheed F-117A one mission in ten is by day; the manual says only at night (START `50BD`) | Left (26 Dec; of these the owner named only the spellings as worth fixing). The game chooses it on purpose |
| "ISCB-1" (START, END) or "ISC B-1" (VGAME) for the minelets | The manual prints both, no outside source settles it, and START and END have no room for the longer one. The misspelled towns are fixed ([D197](bugs.md#d197-fourteen-towns-are-misspelled-on-the-maps)) |
| Older or other spellings of towns on the maps, such as Strassburg, Udorn or Tadmur | Not mistakes |
| What the manual describes and the game never had, such as gear torn off by speed or failures at random | [Listed](manual-errata.md#mechanics-described-in-the-manual-that-are-not-modelled); adding it would be new design. Left (26 Dec), as above |
| Damaged or missing files make the film player or a menu program stop badly | Needs a damaged installation |
| Slips without any effect: START reserves 24 KB twice, SETUP writes an unused joystick flag, three in the logo program, one unused AdLib command, five in SETUP routines nothing calls | Nothing changes |
| Old handlers left behind when a program ends badly, or SETUP is left with Ctrl+C | DOS only; the app is not affected |

## Order and cost

1. Q21 alone, because it corrects a fix that ships today. Built and gated.
2. Waves 1, 2 and 3, with approved owner decisions joining the wave they belong to: 1, 2, 8, 10, 11, 13 and 16 to 18 in wave 1; 3, 4, 5, 14 and 15 in wave 2; 6 in wave 3; SA-14 last. **All three waves and SA-14 are gated and pushed.**
3. Each wave ends with regenerated code, the full gate and a test build. The owner should fly wave 1, because it changes difficulty most.
4. A release follows only when the owner asks.
