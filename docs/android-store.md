# Android store preparation (Blocco E) — everything except the owner's steps

Status: **preparable, not published.** Nothing in this repo has
been uploaded to any store, no publication/upload key exists
here, and the release artifacts are unsigned by design. This
document is the exact remaining path, split into what is already
done and machine-checked versus what only the owner (the maintainer) can
do. Store policies change; re-verify every policy number in
Play Console at submission time — the values below are the
preparation assumptions, not a guarantee of acceptance.

## Already done and checked here

- `python3 tools/nod3_mobile.py build-all` (toolchain outside
  the repo, docs/mobile.md) produces debug APK/AAB
  (debug-signed, debuggable) and release APK/AAB (**unsigned**,
  not debuggable), each with arm64-v8a + armeabi-v7a + x86_64
  `libmain.so`, compiled icon/strings resources, the bundled
  asset, 16 KB ELF LOAD alignment, minSdk 24 / **targetSdk 35**,
  version 1.2.0 (versionCode 3), package `tv.iphox.nod3sensor`,
  only INTERNET + ACCESS_NETWORK_STATE permissions, optional
  touchscreen/accelerometer/low-latency-audio features.
  compileSdk is still 34 (the platform present here); targetSdk
  35 behaviour on a real device is unverified until the device
  run in docs/mobile.md happens — do that run before uploading.
- `python3 tools/nod3_mobile.py store-check` audits the built
  artifacts and drafts read-only: AAB 64-bit native code,
  bundled asset, release unsigned, targetSdk 35, not debuggable,
  permission surface, icon, listing drafts, screenshot, privacy
  draft. It never signs with a release key and never uploads.
- Listing drafts within Play length limits (title 30 / short
  80 / full 4000, gate-checked): `examples/mobile/store/`
  `listing-it.md`, `listing-en.md`.
- Screenshot `examples/mobile/store/screenshot-1080x1920.png`:
  rendered by the same glue draw code from the deterministic
  sample frame (`tools/nod3_mobile.py screenshot`). It is a
  **render, not a device capture**; replace or confirm it with
  a real device screenshot before submission if the store
  review asks. A 512x512 store icon and a 1024x500 feature
  graphic are still missing (owner/design step; the in-app
  launcher icon is a vector drawable).
- Privacy policy draft: `examples/mobile/store/`
  `privacy-policy-draft.md` — not hosted, not in effect.

## Owner-only steps, in order

1. **Device verification first.** Install the debug APK on a
   real device (or KVM emulator) and run the checklist at the
   end of docs/mobile.md (touch, long-press audio, sensor,
   export, lifecycle, net probe). Fix and bump versionCode if
   anything fails; never upload an artifact that has not run.
2. **Play Console account.** Create/verify the developer
   account (identity verification, one-time registration fee —
   check the current amount in Console), accept the developer
   agreement, set up the payments profile only if paid apps or
   in-app purchases are ever planned (this app has neither).
3. **Upload key (owner machine, never in this repo).** Generate
   the upload keystore outside the repo and back it up offline;
   losing it means an upload-key reset through support, losing
   the app-signing key (step 4) is worse. Example shape (choose
   your own passwords; do not commit the file or passwords):

   ```sh
   keytool -genkeypair -keystore ~/nod3-upload.jks \
     -alias upload -keyalg RSA -keysize 2048 -validity 10000
   ```

4. **Play App Signing.** Enroll when creating the app in
   Console and let Google hold the app-signing key; the key
   from step 3 is then only the upload key. Sign the release
   AAB with the upload key before upload, e.g.:

   ```sh
   cp build_general/android/nod3sensor-release-unsigned.aab \
     ~/nod3sensor-release.aab
   jarsigner -keystore ~/nod3-upload.jks \
     ~/nod3sensor-release.aab upload
   ```

   (Rename the signed copy; keep the unsigned artifact as the
   reproducible build output. The release APK, if ever needed
   for direct distribution, is signed with `apksigner` instead
   and must not be the debug key.)
5. **Privacy policy URL.** Review the draft, fill in the
   contact, host it at a public URL under the owner's control,
   and paste the URL into the listing. Required even though the
   app collects nothing, because it declares INTERNET.
6. **Data safety form (draft answers, owner confirms).** No
   data collected, no data shared, no account creation, data
   encrypted in transit: not applicable (the only network use
   is a user-triggered plain-HTTP HEAD probe to example.com
   sending no user data — declare exactly that if the form
   asks; consider removing the probe or moving it to HTTPS
   before a public release to avoid review friction).
7. **Content rating + target audience + ads declarations.**
   Questionnaire draft: no violence/sexual content/gambling/
   user-generated content; not directed at children; contains
   no ads; no in-app purchases.
8. **Listing assets.** Paste the IT/EN drafts, upload the
   screenshot (confirm/replace per above), add the 512x512
   icon and 1024x500 feature graphic, choose category
   (Tools) and contact email.
9. **Testing tracks.** Upload the signed AAB to the internal
   testing track first, install from Play on a real device,
   then closed testing. Note: personal developer accounts
   created recently have historically had to run a closed test
   with a minimum number of testers for a minimum period
   before production access — check the current requirement in
   Console and plan for it; it is calendar time, not code.
10. **Production release.** Promote the tested AAB, write
    release notes, submit for review, answer reviewer questions
    (the INTERNET permission justification is the explicit
    user-gesture probe; there is no background network use).

## Annual / per-release maintenance (preparable here)

- targetSdk: Play raises the required target API level roughly
  yearly for new apps and updates. Bump `TARGET_API` in
  `tools/nod3_mobile.py` + `android:targetSdkVersion` in the
  manifest, install the matching SDK platform, re-run
  `build-all`, `store-check` and both Android gates, and
  re-verify on device (behaviour changes land with targetSdk).
- versionCode must increase on every upload; versionName is
  free-form. Both live in `examples/mobile/AndroidManifest.xml`.
- 16 KB page-size devices: already handled at link time
  (`-Wl,-z,max-page-size=16384`, gate-checked per .so).
- Keep the debug keystore and any upload key out of the repo
  and out of CI logs; the gates only ever use the debug key.
