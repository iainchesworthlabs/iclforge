**The MPEG-TS reader handles more of what broadcast captures contain.** With several programmes it
takes the first that has audio it can read, not only the first listed. A PAT or PMT that is marked
as not current yet is passed over. A table that ends in the packet where the next one starts, or
that starts after another, is read. A packet sent twice, which the standard allows, is used once: it
used to put the same bytes into the audio twice. A damaged packet no longer makes a clear stream look
scrambled.
