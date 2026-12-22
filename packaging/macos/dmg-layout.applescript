-- Lays out the BRTHRHD Client disk image window: the app on the left, Applications on the right.
on run argv
    set volName to item 1 of argv
    tell application "Finder"
        tell disk volName
            open
            set current view of container window to icon view
            set toolbar visible of container window to false
            set statusbar visible of container window to false
            set the bounds of container window to {200, 120, 760, 500}
            set opts to the icon view options of container window
            set arrangement of opts to not arranged
            set icon size of opts to 112
            set text size of opts to 13
            set position of item "BRTHRHD Client.app" of container window to {140, 160}
            set position of item "Applications" of container window to {420, 160}
            set position of item "Read me first.txt" of container window to {280, 310}
            update without registering applications
            delay 1
            close
        end tell
    end tell
end run
