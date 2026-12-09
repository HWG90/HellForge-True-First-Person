# True First Person 0.7.3.1 for HellForge

This preview targets HellForge’s offline game build 25480438. Switch off other first-person mods before enabling True First Person.

## Install

There is one ZIP. It holds three mods, one folder each: `true-first-person`, `overlay-host` (NEST 0.8.3-tfp.5, the in-game UI) and `mcm` (DBF-MCM 0.1.74-hellforge.4, the shared settings menu). HellForge takes one mod per ZIP, so extract it rather than adding the ZIP itself.

- **New installation.** Extract the ZIP. In the HellForge launcher's Mods page, add the manifests from `true-first-person` and `overlay-host`. To use the shared DBF-MCM settings menu, also add the `mcm` manifest.
- **Updating.** Replace your `true-first-person` folder with the new one. Take `overlay-host` too if your NEST is older than 0.8.3-tfp.5: that version brings the mouse cursor back in the menus. Keep your own `mcm` if it is newer.

Enable True First Person and one copy of NEST for the settings panel and placement editor.

## Use

- **U** toggles True First Person in a mission.
- **F10** opens the True First Person page in DBF-MCM. With DBF-MCM disabled, F10 opens the mod’s own NEST panel.
- **Align left hand to grip** guides your support hand onto the fitted foregrip or the weapon’s own grip. Turn it off to use the hand position from the game animation.
- **Steady arms while moving** steadies your hands while looking around and strafing. Reloads and other actions still animate. Both controls are together on the **First person** tab and can be switched independently.
- For less camera motion while standing, choose **Stable** under **Camera style** on the **Locked view** tab. The rifle can still rise and fall with your stride.
- **Page Up** opens the weapon placement editor in a mission. To edit **Normal aim**, press Page Up while in shoulder aim, then release Aim. The rifle keeps its shoulder rotation as the editor opens. Switching weapons before releasing Aim cancels the pending edit. Save the pose and hold Aim again to see it. If you see the view through the sights instead, switch aim mode while holding Aim (middle mouse by default). **ADS** has its own saved placement.
- In the placement editor, **Edit: weapon / Edit: hand** switches between moving the weapon and moving your support hand. The hand position is saved per weapon and per action, like the weapon’s.
- **Undo** (or Ctrl+Z) steps back through your last 32 changes. **Reset**, **Reset all**, **Save all**, **Import** and leaving with unsaved changes ask you to press again to confirm. Hold Ctrl for bigger steps.
- **Export** saves every weapon’s positions to a file you can keep or share, and **Import** loads the newest one. Before a Save all, Reset all, Import or Restore, the editor keeps a backup; **Restore** puts the last backup back exactly as it was.
- **Page Down** lists NEST panels.

## Changes in this preview

- Your arms show in your shadow again in first person.
- Dropping in a hellpod in first person: the view now comes out of the pod level, instead of staring up at the sky after landing.
- The mouse cursor shows again in the settings panel and the placement editor at every screen size (NEST 0.8.3-tfp.5).
- You can now move your support hand in the placement editor, for each weapon and each action. Handy for custom weapon models where the grip sits somewhere else. **Restore** brings back the last backup if you change your mind.
- The placement editor is much harder to mess up by accident: confirmations on the big buttons, Undo, automatic backups, and Export/Import of your weapon positions.
- Weapons the editor used to list as bare codes now show their names (the GL-15 Evictor and the AR-23L Liberator Legacy, for two). Anything without a name shows as “Unknown weapon”. The editor's title shows the name of the weapon you are editing, its bottom line no longer falls below the panel, and the small empty square that sat beside the panel is gone.
- Sleeves and collar on the regular rig: the right sleeve no longer flashes at the edge of the screen when you come back into shoulder aim, and the left sleeve stays put whatever your arm options are. Both arms refresh on the first draw after a weapon switch.
- Switching weapons while moving glides the camera smoothly again with the locked view off.
- The fitted Adjudicator brings the support hand back to the grip more smoothly when you fire or aim right after a reload. The fitted Liberator brings its grip up with the rifle when you redraw it, at the hip or in aim.
- Holstering a scoped rifle from full aim hides the scope as it leaves and eases bigger camera moves.
- Coming back to a rifle in shoulder aim while standing, crouching or turning is smoother, at 30 FPS too.

## Earlier changes in the 0.7.1 previews

- The regular rig refreshes the support arm as a rifle comes back from the sidearm. The first-person sleeve flash reproduced on the fitted Liberator and Adjudicator cleared in the matched swaps, including when Aim stays held or the sidearm draw is interrupted.
- The view carries through rifle and scope swaps while moving. Releasing a magnified scope during a strafe also eases the return to the regular view.
- The LAS-98 Laser Cannon stays in first person when its native view lacks a separate sight node. Returning to a rifle from the Laser Cannon uses the smoothed camera handoff.
- With **Align left hand to grip** enabled, the support wrist and fingers hold a fixed pose on a fitted foregrip once seated. The hand can still release for a reload or another action. This works with either **Steady arms while moving** setting.
- Casings leave the current ejection port while you strafe in shoulder aim. On the Stalwart, MG-43 and MG-206, the casing and belt link each leave their own port. The Deadeye still ejects when its lever cycles.
- With **Align left hand to grip** enabled, the support hand stays on the fitted grip as you raise the rifle into shoulder aim. The forearm stays visible even on a quick tap. This works with either **Steady arms while moving** setting.
- Releasing shoulder aim as the support hand returns from a reload lets it finish the reach. If you aim again while the wrist is turning back to hip, it reverses from its current pose. Tested on the fitted Liberator while strafing.
- Casings track the ejection port when you reverse strafe and turn mid-burst on the fitted Liberator.
- Casings follow the ejection port while strafing through scope release on the fitted Liberator and Eruptor.
- On an empty reload, the fitted Liberator’s support hand follows the replacement magazine and the fitted Adjudicator’s trigger hand follows the bolt.
- On the fitted Liberator, the support hand’s swing after releasing the old magazine is smoother during an empty diagonal reload at 30 FPS.
- On a moving reload with a round still chambered, the fitted Liberator’s support hand reaches under the foregrip. Raising shoulder aim near the end keeps the hand on the same return path.
- After seating the magazine on a moving reload, the fitted Liberator starts the return to its vertical grip earlier. On an empty reload the support hand then holds the grip through the bolt cycle.
- The fitted Liberator Penetrator also takes that return path during a moving chambered reload. On an empty reload it seats the support hand after the magazine goes in and holds the grip while the trigger hand works the bolt.
- With **Align left hand to grip** on and **Steady arms while moving** off, the fitted Liberator and Liberator Penetrator keep their trigger hand on the rear grip during a hip reload with a round still chambered. The elbow still follows the reload.
- The fitted Adjudicator also keeps its trigger hand on the rear grip during a chambered hip reload. The trigger hand still reaches the bolt on an empty reload.
- The fitted Diligence keeps its trigger hand and thumb on the rear grip during a chambered hip reload.
- The fitted Diligence’s support hand approaches its vertical grip from underneath after a moving reload with either **Steady arms while moving** setting. The reach continues if you raise shoulder aim after it starts.
- On an empty reload with the wrapped thumb, the support hand turns clear of the fitted Diligence’s vertical grip as it lets go for the magazine.
- With a wrapped thumb, the fitted Diligence turns its support palm around the vertical grip after the bolt closes on an empty reload. This part of the reload uses the correction with either **Steady arms while moving** setting.
- The fitted Diligence spreads the support hand’s post-bolt swing across more frames during an empty reload. Raising shoulder aim during the swing carries the hand around the vertical grip before it makes the final reach.
- The fitted Diligence paces the sweep from the foregrip to the old magazine during an empty reload. If you raise aim during the magazine reach and release it before the bolt cycle, the hand takes the hip path back to the grip.
- Holding shoulder aim through an empty reload on the fitted Diligence guides the support hand clear of the vertical grip as it reaches for the magazine and again as it returns from the bolt. The correction works with either **Steady arms while moving** setting.
- With Steady Arms off, the Diligence’s wrapped thumb clears the foregrip on the first release draw while the wrist is still seated.
- The fitted Diligence’s support hand keeps its grip-clearance correction through the final approach after a chambered hip reload with Steady Arms off.
- The support arm eases back to the grip from the last displayed pose when a reload ends at the hip. It can settle on the grip while the trigger hand finishes the bolt action on the fitted Liberator.
- At wide locked fields of view, the regular rig eases the left knee outward in a crouch while preserving the foot pose and the body view when looking down.
- Swapping from a magnifying scope eases back to your hip field of view. Holding aim through the swap keeps that field of view on a sidearm with an unzoomed sight.
- The departing weapon stays visible longer while the rig's sleeves briefly move with the body during a swap.
- The camera-fix build reduces the camera jump when you draw your sidearm while moving during a reload.
- The first attached draw and the exit from a sprint vault have gentler camera and weapon transitions.

The Liberator with a Vertical Grip was the main test setup. RC25 also tested interrupted reloads on the fitted Diligence and Adjudicator with **Steady arms while moving** both on and off. Earlier reload checks covered the Punisher Plasma. Grip positioning can vary by weapon and attachment. The private first-person rig is a separate preview.
