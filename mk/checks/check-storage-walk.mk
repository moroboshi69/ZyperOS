CHECKS += check-storage-walk
#| MENU > System > Storage with a tab for each card, in the real launcher (DESIGN.md 11.32): desk
#| mode's dummy window as the R36S, cardslot a state file (`ZYPEROS_CARDSLOT_STATE`) and a FIFO
#| (`ZYPEROS_CARDSLOT_CTL`) of the walk's own, the card a folder (`ZYPEROS_CARD2`). MENU's row with
#| both cards' room; Storage on the System Card's tab, L1 nothing, R1 the Second Card's; Use for
#| Games off and on with its pop-ups; Eject asking cardslot "eject" and waiting under
#| "Ejecting..." for its answer, "ejected" and "refused eject busy"; Repair on a card whose check
#| found errors, asked first (Cancel asks nothing), "repair" on the FIFO and "Repairing..." until
#| the card is mounted again and read, then "refused repair busy", something left and nothing left
#| (no Repair row after); a card the kernel made read-only since it was read, Repair offered again
#| until it takes writes; a card whose mount the kernel refused (its exFAT known): A Repair at its
#| foot, asked first, "Repairing..." until it is mounted and read, "It could not be repaired." when
#| it is refused again; an unreadable card no Repair; the card pulled out, "No card in TF2"; pulled out, and
#| put in again, after a repair and before the page has read it (`ZYPEROS_STORAGE_HOLD`, a file,
#| holds its walk): "Repairing..." ends and the tab says what is so; as the Pixel 2, one slot, and an
#| R36S whose system has no cardslot: no tab, MENU's row the system card's alone. The card holds
#| three apps (made as check-apps-shelf makes them): no Apps row on an image that starts none; on
#| one that does, Apps a row of the card with "3 apps", its page the apps largest first and Other
#| Files last, the cursor on its app through X's orders, Remove App asked from it (Cancel keeps the card), the app's folder gone with its
#| saves and nothing else (its card folder, what a link in its saves points at, a link named as an
#| app and a name of 200 letters stay), and the page and the shelf behind going on without it
