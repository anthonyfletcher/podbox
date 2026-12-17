- Vinyl has moved to a submenu of its own, **Sound Settings > Effects >
  Vinyl**, where its switch is now called **Record Sound**. Your setting is
  kept.
- With **Headphone Correction** on, the player works out its fit of your EQ
  and the correction again once after updating, which takes a few seconds in
  the background.
- This update fixes a fault that could lose changes the player made to its
  disk: a file it deleted, renamed or wrote could keep its old name or size,
  or share space with another file. Thumbnails and the database suffered
  most. Damage from before the update stays until it is repaired: check the
  disk once on a computer (`chkdsk /f` on Windows, First Aid on a Mac), then
  run **Rebuild Art Cache**.
- The **Database Log** no longer lists every file a scan looks at, which
  filled its five files within a minute on a large library. It keeps the
  database's loads, scans and rebuilds, and each file a scan could not read.
