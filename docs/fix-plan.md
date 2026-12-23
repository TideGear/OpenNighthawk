# Fix plan for D110 to D166

Written 22 December 2026 for the owner. **Nothing here is built yet.** Test evidence is in [bugs.md](bugs.md); counts, trials and the Mac comparison
are in [gameplay-audit.md](gameplay-audit.md).

Every entry says what goes wrong, why to fix it or not, how, and what could be wrong with that advice. "Where" is for whoever builds it.

| Part | Entries | Recommendation |
|---|---|---|
| [Wave 1](#wave-1-combat-and-detection): combat and detection | 13, Q21 (also logged as D144) included | Fix all |
| [Wave 2](#wave-2-flight-navigation-and-displays): flight, navigation, displays | 16 | Fix all |
| [Wave 3](#wave-3-scoring-screens-start-up-and-sound): scoring, screens, start-up, sound | 14 | Fix all |
| [Owner decisions](#owner-decisions) | 12 | 7 fix, 1 option, 4 leave |

D145 is left out: it cannot happen in play.

**Changes difficulty:** D110, D112, D117, D118 and D122 most; D111, D121, D123, D124, D131 and question 10 somewhat.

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
- **How.** Let the game run its own impact calculation at any bank, and skip only the drawing that is meant to be hidden when banked. The held value goes away.
- **Doubt and effect.** No version shows the intended width in a steep bank. This gives the width the game would show at the same place with less bank. It replaces the owner's choice of 25 October to keep the previous width.
- **Where.** VGAME `AD81`-`ADD8`, `AE9F`. Shares `9EFA` with D118, D124, D133 and D159.

### D111. Enemy radar scanning breaks down after 36 minutes

- **Issue.** The frame counter is read as a signed number. Past 32,767 it looks negative, and 11 of the 12 aircraft slots stop scanning for you. The same fault wipes map data: whole mountains vanished and sea was drawn as land. In normal play it starts after about 36 minutes, or 18 in accelerated time, and lasts as long again.
- **Why.** Long missions become much easier and can look broken. The fuel code reads the same counter correctly.
- **How.** Read the counter as unsigned in both places, and in the radio-beacon label, which has a harmless version of the fault.
- **Doubt and effect.** No real doubt. Enemy aircraft stay alert in long missions.
- **Where.** VGAME `627F`, `47D9`-`47DC`, `B012`.

### D110. Expired flares and chaff keep working

- **Issue.** When a flare or chaff burns out, its timer stops but its record stays. Missiles look only at the record, so it goes on fooling them until the slot is reused. The map hides it, so you cannot see why.
- **Why.** The map treats it as gone, the manual says missiles resume seeking, and the Mac clears it.
- **How.** Clear the record when its timer reaches zero.
- **Doubt and effect.** Countermeasures get weaker than DOS players are used to. With this and separate timers (question 2), hits went from 2 to 8 in about 115 launches. Without countermeasures nothing changes.
- **Where.** VGAME `4738`-`4775`. Built with questions 1 and 2.

### D112. Infrared missile generations are swapped

- **Issue.** First-generation heat-seekers (AA-2, SA-N-5) should need to see your tail. Second-generation ones (AA-8, AIM-9W, SA-13) should work from any side. The seeker has them the wrong way round.
- **Why.** The manual states the rule, and the game's own jammer code treats the two generations correctly.
- **How.** Test for the other generation. One comparison changes.
- **Doubt and effect.** Difficulty moves both ways: older missiles can be avoided by turning, newer ones become dangerous head-on. In trials the total barely moved (51 hits to 53). The Mac has the same fault.
- **Where.** VGAME `72B0`.

### D113. The gear penalty depends on unrelated switches

- **Issue.** In the Lockheed aircraft, lowered gear should make you easier to detect. The game checks a whole word of switches, so flaps, brakes, jammers, an open bay or the landing display cancel the penalty.
- **Why.** The gear key and gear lamp check only the gear switch.
- **How.** Check only the gear switch.
- **Doubt and effect.** No real doubt. You are slightly easier to detect with the gear down. No recorded flight would have ended differently.
- **Where.** VGAME `4566`.

### D114. A target exactly behind counts as ahead

- **Issue.** One angle, exactly 180 degrees, cannot be made positive in the game's arithmetic and passes tests for "nearly straight ahead". Radar, launches and missile seekers accept it, a photo taken facing directly away counts, and you survive ejecting exactly upside down.
- **Why.** Directly behind is not ahead.
- **How.** Make the absolute-value routine return the largest positive number in that case. All its callers are checked first. If any depends on the old result, the six known tests are corrected instead.
- **Doubt and effect.** Very rare, one step in 65,536. Drawing code uses the same routine often, so speed is measured too.
- **Where.** VGAME `EE0C`; tests `561A`, `647E`, `65DB`, `7286`, `CD04`, `A66A`.

### D115. A very distant radar can lock you instantly

- **Issue.** A multiplication overflows. On Elite, an F-5 or MiG-21 about 495 km away can get a huge return instead of none.
- **Why.** A radar with a 40 km range cannot see 495 km.
- **How.** Keep the full result of the multiplication before scaling it.
- **Doubt and effect.** No doubt. Never seen in 18 recorded flights.
- **Where.** VGAME `5582`.

### D116. Ground radars can go quiet after a long calm

- **Issue.** A countdown between ground scans has no floor. After about 36 minutes without any radar return it wraps to a large number and blocks ground scans.
- **Why.** It is a countdown and should stop at zero.
- **How.** Stop it at its floor.
- **Doubt and effect.** No doubt. Very unlikely: the longest calm in 18 recorded flights was 456 updates, and it takes 32,770.
- **Where.** VGAME `5286`, tested at `5138`.

### D117. Enemy cannon shots vanish after one frame

- **Issue.** Enemy fighters fire tracers, but each is erased on the next frame, before it can reach you. All 23 enemy shots in the owner's flights and all 205 in scripted ones were lost.
- **Why.** The shot is given a speed and moved every frame, which is pointless for a single frame. The code just above clears wreck smoke correctly. The manual gives enemy cannon a 3 km range.
- **How.** Clear a shot's slot only on the first of its four frames, as the smoke code does.
- **Doubt and effect.** Enemy fighters become dangerous at gun range, which nobody has met in this game. How much is not measured. Before the wave is accepted, fighters are held at gun range from every side and hits per minute are reported to the owner. The Mac has the same fault.
- **Where.** VGAME `5876`. Ships with D118.

### D118. Gunfire counts only if you can see it

- **Issue.** Hits from tracers are tested after the code that skips anything off screen. A shot from behind cannot hurt you in the forward view, and your own shots miss if you look away.
- **Why.** Being hit should not depend on where you look.
- **How.** Off screen, skip the drawing but still run the hit tests.
- **Doubt and effect.** No doubt about the fault. D117 hides it today. Fixing D117 alone would leave you safe from behind, which is where fighters attack.
- **Where.** VGAME `A239`-`A245`, resuming at `9FA1`.

### D121. Countermeasures are used up with nothing released

- **Issue.** Flares and chaff share three slots, and the decoy has one. Press again while they are busy and you lose a round and hear the sound, but nothing is released.
- **Why.** You should not pay for something that did not happen.
- **How.** Look for a free slot first. If there is none, keep the round and stay silent.
- **Doubt and effect.** A round lost to a *damaged* dispenser may be deliberate, so that stays. You keep more rounds, which softens D110 and D122 a little.
- **Where.** VGAME `4640`, `4657`-`4697`.

### D123. A fifth weapon in flight is wasted

- **Issue.** Only four of your weapons can fly at once. Release a fifth and it is taken from the bay and logged, but never launched, with no message.
- **Why.** The same reason as D121.
- **How.** Look for a free slot before taking the weapon. If there is none, nothing happens.
- **Doubt and effect.** No real doubt. Rare. A log without the phantom release also keeps the debriefing right.
- **Where.** VGAME `76ED`-`7735`.

### D131. Aircraft fly to a place that does not exist

- **Issue.** When an aircraft picks somewhere to patrol, the choice can land one past the end of the list. That entry is empty, so it heads for the corner of the map. The most common bug of all: 53 of the owner's 91 flights.
- **Why.** An empty entry is not a destination.
- **How.** Choose among the real sites only.
- **Doubt and effect.** No doubt. A few more enemy aircraft stay where you might meet them.
- **Where.** VGAME `5969`-`5974`.

## Wave 2: flight, navigation and displays

### D119. Home and End move the mission clock

- **Issue.** With the navigation display up, Home takes 60 seconds off the mission clock and End adds 60. Keypad 7 and 1 do the same, and they are also steering keys. Holding keypad 1 for a second added about 10 minutes.
- **Why.** The clock decides whether landings and drops are on time. In a test, 18 presses lost the credit for a landing.
- **How.** Ignore those keys there. Steering is unaffected.
- **Doubt and effect.** They look like a leftover test control, because the manual gives them no function. That cannot be proven. The fix also removes a way to win back a missed deadline.
- **Where.** VGAME `D2CC`, `D2D4`.

### D120. The autopilot works only in the forward view

- **Issue.** The bearing to the next waypoint, and the step to the one after, are worked out while drawing the main HUD. Look sideways or outside and the jet flies on past the waypoint. With the small HUD it circles the first waypoint for ever.
- **Why.** The same autopilot should fly the same way whatever you look at.
- **How.** When the main HUD is not drawn, do the same calculation once per frame.
- **Doubt and effect.** The manual does not promise that waypoints step on by themselves. The forward view already does it, so this makes the others match. It is the largest change in this wave, because the calculation must be run from a second place.
- **Where.** VGAME `79BE`, `7F90`-`7FDD`, `[C0A4]`, `[2EAE]`.

### D124. Cannon rounds are judged at the last explosion

- **Issue.** While an explosion is on screen, your rounds are judged at its position, not where they landed. Strafing anywhere can finish a target you had only damaged, and rounds on the next target are lost for about a second.
- **Why.** A round should count where it lands.
- **How.** Give the hit test each round's own position. The explosion on screen keeps its place.
- **Doubt and effect.** No doubt. Strafing gets more honest in both directions.
- **Where.** VGAME `A101`-`A13A`. Shares code with D159 and Q12.

### D159. A gun hit moves your designated target

- **Issue.** If you have designated a building that is not on the target list, a cannon round hitting another building silently changes the designation.
- **Why.** Bombs do not do this, and you did not ask for it.
- **How.** Put your designation back after the round has been judged.
- **Doubt and effect.** No real doubt. Rare.
- **Where.** VGAME `A135`, `B850`, record 0 at `B2D0`.

### D126. The carrier catapult works in mid-air

- **Issue.** Over a carrier's deck area at any height, retracting the brakes at full throttle sets your speed to 50 knots. At 3,000 feet a jet doing 487 knots dropped to 57.
- **Why.** It is a catapult, so you must be on it.
- **How.** Also require the jet to be on the deck.
- **Doubt and effect.** No doubt. A normal carrier launch is tested as the control.
- **Where.** VGAME `2025`-`2033`.

### D128. The carrier glide slope reverses below 128 feet

- **Issue.** Below deck height the landing bar jumps to the bottom, telling a pilot who is already too low to descend.
- **Why.** It is a sign error, and dangerous advice.
- **How.** Keep the sign when scaling the height.
- **Doubt and effect.** No doubt. The Mac has the same fault.
- **Where.** VGAME `9811`.

### D130. The autopilot can settle 4,096 feet too low

- **Issue.** If the jet sinks more than 2,048 feet below its set height, the sum overflows. The autopilot dives and levels off 4,096 feet low.
- **Why.** It should climb back to the height you set, and near the ground this could kill you.
- **How.** Limit the difference before it is multiplied. The next step limits it anyway.
- **Doubt and effect.** No doubt.
- **Where.** VGAME `228E`-`2295`.

### D132. The fuel projection is too hopeful

- **Issue.** The map's fuel estimate leaves out part of the burn. At 50% throttle it predicts 60 where 96 is used, and at 30% it predicts none.
- **Why.** You plan your return with it.
- **How.** Use the real burn formula in the estimate.
- **Doubt and effect.** No real doubt. The estimate becomes less generous at low throttle. Real fuel use does not change.
- **Where.** VGAME `90BD`-`90E9`, burn at `2519`-`2551`. Shares a display with D143.

### D133. Laser-guided bombs lock on targets behind you

- **Issue.** The "is it ahead?" test reads an old value when the target is out of view. Fly past a target and LOCK stays lit, but bombs released then miss.
- **Why.** The display promises a hit that cannot happen. The Maverick refuses such a lock.
- **How.** Light LOCK only when the target is within 22.5 degrees of the nose, using the bearing the routine has just worked out. That is the limit the bomb's own steering uses.
- **Doubt and effect.** No real doubt. Measured on 22 December: bombs released 22 degrees off reach the target and 23 degrees off do not, left or right, at 250 to 550 knots, 4,000 to 20,000 feet and 2.5 to 10 km. Only the LOCK sign changes. The bomb steers by itself with or without it. LOCK can still light when you are too close to hit; that is not part of this fault.
- **Where.** VGAME `A3CE`-`A3F1`, bearing `[952E]`; steering limit 1000h at `7286`. Difficulty effect: none.

### D141. Parked jets can stand at the wrong height

- **Issue.** Parked jets take their ground height from the field nearest *you*, not their own. With a carrier nearest, jets on land float at deck height.
- **Why.** They are parked on their own field.
- **How.** Look up the jet's own field.
- **Doubt and effect.** No doubt. Checked beside the parked-jet fixes D105 and D106.
- **Where.** VGAME `6152`.

### D142. Closing the throttle stops a fuel leak

- **Issue.** With the throttle at zero the whole fuel step is skipped, leak included. A holed tank stops leaking.
- **Why.** The leak does not depend on the engine.
- **How.** At zero throttle, still take off the leak.
- **Doubt and effect.** No real doubt. It removes a trick for saving fuel in a damaged jet.
- **Where.** VGAME `252A`-`2551`.

### D143. The fuel bar reads full when fuel is nearly gone

- **Issue.** On the map's fuel bar, a very large shortage is mistaken for a wrapped number and drawn as full.
- **Why.** It is wrong at the moment it matters most.
- **How.** Draw any shortage as empty.
- **Doubt and effect.** No doubt. The shared limiter is not touched, because other code relies on it.
- **Where.** VGAME `928B`.

### D146. The supply message checks only one station

- **Issue.** "Drop supplies now" looks only at whether the first weapon station holds something. A Maverick there brings up the message, and supplies on another station do not.
- **Why.** The message should mean that you have supplies to drop.
- **How.** Look for supplies on every station.
- **Doubt and effect.** No real doubt. Message only.
- **Where.** VGAME `B083`.

### D155. The fourth missile has no camera view

- **Issue.** Your weapons use four slots, but the camera accepts only three of them.
- **Why.** It is an off-by-one error.
- **How.** Accept the fourth slot.
- **Doubt and effect.** No doubt. It needs four of your weapons in the air.
- **Where.** VGAME `A81B`-`A820`.

### D158. The waypoint clock runs past midnight

- **Issue.** On long night flights the waypoint display shows times such as 24:47 and 26:03.
- **Why.** Clocks go back to 00:00.
- **How.** Wrap the displayed time at 24 hours.
- **Doubt and effect.** No doubt. Display only.
- **Where.** VGAME `92CD`-`9319`.

### D162. A parachute can appear in the wrong place

- **Issue.** When you shoot down an aircraft, its parachute is drawn by a distance test that wraps every 8 km. A far-away one can appear large in front of you.
- **Why.** Something 8 km away is not close by.
- **How.** Use the full distance for this one object.
- **Doubt and effect.** The same shortcut serves other models, and two parked jets depend on it. That is why Q11 was retired. So only the parachute's own call changes. Near ones look as before.
- **Where.** VGAME `9E43`, `BB0D`.

## Wave 3: scoring, screens, start-up and sound

### D134. Destroying a building marks its copies

- **Issue.** Map tiles share one list of buildings. Destroy one and its copies elsewhere are marked too. Hitting a copy later is logged as the wrong type and changes a number in an aircraft's record.
- **Why.** A copy elsewhere is still an ordinary building, and a hit should not touch an aircraft.
- **How.** Ignore the "destroyed" mark when counting and logging a hit.
- **Doubt and effect.** No doubt about the count. The satellite map may also stop drawing the copies. That is known from the code only, so it is tested first and handled separately.
- **Where.** VGAME `74CC`-`74DA`, `13F1`. Must cover D34's extra records.

### D137. The world screen saves your old choices

- **Issue.** Choose a theatre, tension and mission type, quit before flying, and your choices are lost. The game saves the pilot list before updating it.
- **Why.** The save there has no other purpose.
- **How.** Copy the new choices into the list just before that save.
- **Doubt and effect.** No real doubt. It writes the roster file, so the saved file is compared byte by byte: only the three choices may change.
- **Where.** START `5DFE`, `7272`.

### D140. Some unauthorised targets are not counted

- **Issue.** Hit certain ground targets you were not cleared for and you lose the points, but the debriefing's count of unauthorised kills does not go up.
- **Why.** The code for other ground targets counts them.
- **How.** Count the target when there is a penalty, not when there is none.
- **Doubt and effect.** No real doubt. Your score is the same. Only the reported count changes.
- **Where.** END `324A`, counter `[6D88]`; matching code `3495`-`349F`.

### D147. A very long flight can wrongly earn the Medal of Honor

- **Issue.** The event log holds 255 entries. If it fills, the end-of-flight entry is lost, a negative score is never reset to 0, and the award code reads it as enormous.
- **Why.** A bad flight should not earn the highest medal.
- **How.** Count a negative rating as 0 in the award step too.
- **Doubt and effect.** No doubt. It takes over two hours in one flight. D12 already fixes the best-rating half.
- **Where.** END `3059`, `2476`.

### D150. Alt+Q then N garbles the debriefing

- **Issue.** If you answer No to the quit question, the next report text is printed over the old.
- **Why.** The screen should be as you left it.
- **How.** Restore the page state after No.
- **Doubt and effect.** No doubt.
- **Where.** END `2197`, `3E61`.

### D151. The last box on the briefing map ignores clicks

- **Issue.** The click search stops one box early.
- **Why.** It is an off-by-one error. The Mac checks every box.
- **How.** Include the last box.
- **Doubt and effect.** No doubt. You may never meet it: the last site had no box in all 8 recorded briefings.
- **Where.** START `0FF7`-`0FFF`.

### D156. The quiz can leave out the right answer

- **Issue.** The aircraft quiz hides two of 20 names. If they are neighbours, a counting slip can drop the last name, and about 1 quiz in 190 cannot be answered.
- **Why.** A quiz must be answerable. The Mac handles this case correctly.
- **How.** Check again after skipping a name, as the Mac does.
- **Doubt and effect.** No doubt. It matters only with the QUIZ option on.
- **Where.** START `057E`.

### D135. The logo hangs near half past the hour

- **Issue.** The opening logo uses half of the PC's clock value. Once an hour, near half past, that half changes sign and the logo never ends. The keyboard does nothing.
- **Why.** A hang at start-up is never intended.
- **How.** Compare elapsed time in a way that wrapping cannot upset.
- **Doubt and effect.** No doubt. The normal logo length must not change.
- **Where.** MPS_LOGO `0006:026B`, `0045:0062`.

### D165. The debriefing hangs just before midnight

- **Issue.** A short wait during the fade never ends if it starts in the last fifth of a second before midnight.
- **Why.** The same kind of fault as D135.
- **How.** The same cure: measure elapsed time, allowing for midnight.
- **Doubt and effect.** No doubt. Very rare.
- **Where.** END `1708`.

### D136. Shift can leave the keyboard stick stuck

- **Issue.** Let go of a steering key while Shift is down and the game never notices. The jet keeps turning until you tap that key again.
- **Why.** The key is up, so the stick should centre.
- **How.** Act on key releases even while Shift is down. Presses with Shift stay ignored, as now.
- **Doubt and effect.** No doubt. The handler reads every key, so all Shift combinations are tested.
- **Where.** VGAME `1132:006C`.

### D138. Unplugging the joystick ends the menus

- **Issue.** If the joystick stops answering, START and END divide by a bad number and crash. The game then goes straight into the flight.
- **Why.** A missing joystick should not end the program.
- **How.** Treat no answer as centred.
- **Doubt and effect.** In flight the game reads the same failure as full deflection. That is a separate matter and is not changed.
- **Where.** START `84B1`-`84E4`, END `441D`-`4450`. Same kind as Q4.

### D152. An MT-32 sound sends bad data

- **Issue.** One sound bends its pitch without a limit and sends values the MT-32 can take for commands.
- **Why.** MIDI data must stay between 0 and 7Fh.
- **How.** Limit the value, as Q16 does for volume.
- **Doubt and effect.** No doubt. Roland only. The recorded output is compared, and nothing else may change.
- **Where.** RSOUND `023E:04B9`, `0371`.

### D153. The MT-32 landing music leaves notes hanging

- **Issue.** The tune plays six-note chords, but the driver remembers only four notes to end. Some hang for up to 30 seconds.
- **Why.** Every note should end.
- **How.** Remember all six.
- **Doubt and effect.** No doubt about the fault. The two extra notes must be stored outside the driver, so this is one of the few fixes that adds state. Roland only.
- **Where.** RSOUND `023E:0002`.

### D154. AdLib explosions always sound the same

- **Issue.** The driver has several explosion variations but always picks the same one, because its random choice reads a fixed value.
- **Why.** The variations are there, and the Roland driver picks at random.
- **How.** Pick at random, as the Roland driver does.
- **Doubt and effect.** This one is heard, so the owner gets a recording before it becomes the default. The other sounds must not change.
- **Where.** ASOUND `01B6:0876`, `085F`.

## Owner decisions

The original intent is less clear here. The owner has read these explanations; approval is still open.

### 1 (D122). A flare or chaff behind a missile destroys it. Recommendation: fix

- **Issue.** One routine asks "can this missile see its target?" for you and for your decoys. If the thing checked is far behind the missile, the missile is deleted. That suits you as the target, but a decoy behind the missile triggers it too, even one dropped before the launch.
- **Why.** It looks like a side effect of sharing the routine.
- **How.** Apply the "lost target" rule only when checking the player. A decoy ahead still pulls a missile away.
- **Doubt and effect.** The doubt: a missile flying past your decoy may be meant to lose you. The largest change in difficulty: hits per 115 launches with countermeasures are 2 today, 8 with D110, 16 with both. Without countermeasures, 51 of 90, unchanged.
- **Where.** VGAME `7291`-`72A8`, called from `71A7`.

### 2 (D110, second half). Only one countermeasure counts down at a time. Recommendation: fix

- **Issue.** The countdown stops at the first active item, so flares and chaff wait their turn. A decoy freezes them for up to 56 seconds.
- **Why.** Each item has its own timer, which is pointless if only one runs.
- **How.** Let the loop go on through all four.
- **Doubt and effect.** The doubt: the Mac programmers edited this routine and kept it. Its effect is included in the figures for D110.
- **Where.** VGAME `4757`-`4775`.

### 3 (D127). Stalls depend on the frame rate. Recommendation: fix

- **Issue.** Below stall speed the nose drops a fixed amount per update: 14 degrees a second at 5 updates, 26 at 9, 44 at our 15.
- **Why.** The other rates are scaled for the frame rate. This one was missed.
- **How.** Scale it to match 8 updates a second, about 23 degrees.
- **Doubt and effect.** The reference speed is a choice, because the code gives none. Stalls get gentler than today.
- **Where.** VGAME `2977`-`2980`.

### 4 (D129). The wait after parking is too short. Recommendation: fix

- **Issue.** The pause before a flight ends should last the same on any PC, but the formula works the wrong way round. It is now 1 to 2 seconds.
- **Why.** You barely see that you have parked.
- **How.** Count real seconds, about 6.
- **Doubt and effect.** The code does not show the intended time. 6 seconds is roughly what 8 updates a second gives.
- **Where.** VGAME `4240`-`4268`.

### 5 (D125). Mountains do not count in outside views. Recommendation: leave

- **Issue.** A mountain is detected when the camera is inside it, and outside views ignore that. So in those views you can fly through mountains.
- **Why.** If it counted, a chase camera clipping a hill would crash a jet that was flying safely. Ignoring it looks deliberate.
- **How.** If wanted: a new test on the jet's own position.
- **Doubt and effect.** That would be a new feature with a risk of false crashes. The Mac counts it in every view.
- **Where.** VGAME `42E5`.

### 6 (D148, D157). The Purple Heart page can be skipped. Recommendation: fix

- **Issue.** The game remembers one award to show. A points medal overwrites the Purple Heart, and a promotion clears it. The pilot's record is right.
- **Why.** You earned it and are never told.
- **How.** Remember that it was earned, and show its existing page before the other award.
- **Doubt and effect.** The doubt: the promotion case clears it on purpose, perhaps to keep the debriefing short. This adds a page to the sequence, so every mix of awards is tested.
- **Where.** END `2476`, `2A01`, `22DA`-`22DD`, `[643A]`.

### 7 (D149). A captured pilot is promoted on mission 99. Recommendation: leave

- **Issue.** Capture normally delays a promotion, but not at one rank with exactly 99 missions.
- **Why.** Someone wrote that exact case, probably because there is no later mission to wait for.
- **How.** If wanted: remove the exception.
- **Doubt and effect.** That pilot could then never get the promotion.
- **Where.** END `2B85`-`2B91`.

### 8 (D163). The Rockeyes' ratings are swapped. Recommendation: fix

- **Issue.** The plain Rockeye has the ratings the manual gives the laser-guided Rockeye II, and the other way round. In tests it destroyed targets 25% further from where it landed.
- **Why.** Each row is exactly the other's in the manual, and the rest of the bomb and missile table follows the manual closely.
- **How.** Exchange the two rows of numbers.
- **Doubt and effect.** The doubt: the manual could be the one that is wrong, and the Mac has the same table. The plain Rockeye gets weaker, the guided one stronger.
- **Where.** VGAME data `3898 + 16 x 7` and `+ 16 x 11`.

### 9 (SA-14). Infantry missiles never fire. Recommendation: an option, off by default

- **Issue.** A finished routine launches shoulder-fired missiles over enemy troops, but nothing calls it. The manual describes these ambushes and the briefing map marks the areas.
- **Why.** It may have been cut on purpose, so it should not be forced on anyone.
- **How.** Call the original routine once per game second. It already limits itself to one try every 16 seconds, in marked areas.
- **Doubt and effect.** It adds a threat no DOS player has met. It is a restored feature, not a repair, so it is built last.
- **Where.** VGAME `5737`.

### 10. Missiles keep guidance after their launcher is destroyed. Recommendation: fix

- **Issue.** A distant missile checks whether its launcher still tracks you and flies straight if not. Destroying the launcher never clears its tracking mark, so the missile keeps following you.
- **Why.** The check exists for this purpose, and the manual (p. 79) says guidance needs continued tracking.
- **How.** Clear the mark when a site or aircraft is destroyed.
- **Doubt and effect.** The doubt: every version does it. This helps the player, because destroying the launcher becomes a real defence. Within about 8 km missiles still home on their own.
- **Where.** VGAME `71E1`, `71FD`; destruction at `73C8` and `72D8`. It gets its own D number when built.

### 11. Friendly and neutral aircraft raise the enemy alarm. Recommendation: leave

- **Issue.** A friendly or neutral aircraft that spots you can trigger the enemy alarm. Neutral ground sites are left out of this, aircraft are not.
- **Why.** The manual (p. 95) warns you not to be seen by neutrals, so part of it is by design.
- **How.** If wanted: skip the alarm for friendly aircraft only.
- **Doubt and effect.** Friendly aircraft raising it does look wrong, but that cannot be proven.
- **Where.** VGAME `654F`, compare `5414`.

### 12 (D139, D160, D161, D164, D166). Faults that cannot matter in this app. Recommendation: leave

- **Issue.** D139: START and END crash on a monochrome VGA monitor. D160: a missing game file leaves the timer connected. D161: the logo hangs if the chosen sound card is absent. D164: Ctrl+Break points at old memory after quitting to DOS. D166: speech across midnight sets the PC's date back a day.
- **Why.** The app provides the display and sound card, closes with the game and never sets your clock. Only a damaged installation could meet D160.
- **How.** If wanted: each is a small clean-up.
- **Doubt and effect.** You would see no difference, and every added fix carries some risk.
- **Where.** START `8424`, END `4390`; MPS_LOGO `0006:0072`; END `3F62`; sound drivers `2734`.

## Not planned

The remaining "probably" and "too small to matter" items in the two audits stay as they are.

## Order and cost

1. Q21 alone, because it corrects a fix that ships today.
2. Waves 1, 2 and 3, with approved owner decisions joining the wave they belong to: 1, 2, 8 and 10 in wave 1; 3 and 4 in wave 2; 6 in wave 3; SA-14 last.
3. Each wave ends with regenerated code, the full gate and a test build. The owner should fly wave 1, because it changes difficulty most.
4. A release follows only when the owner asks.
