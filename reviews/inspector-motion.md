# Inspector motion · 2026-12-12

Issue #1 claim 7657674222. On 6e1fd52, moving a selected track from
east 0.19 to 0.17 shifted Close by 604 px even though the marker cleared
both inspector positions. The SDL regression reported
`Inspector changed sides incorrectly at east 0.17`.

Use the existing SDL simulator with `SDL_VIDEODRIVER=dummy <simulator> --test`.
The revised production UI retained Close while the position oscillated
inside the clear area and moved the card as needed on either side.
The test pressed Close, injected a position update, then released the
same point and verified deselection. The full pointer workflow passed
on the #28 source and again with this patch over the combined rehearsal
tree 7441674a5aa2bd2f2cd961f4ddaee3518de61204. This is host simulation.
Physical touch and live flight timing remain unverified.
