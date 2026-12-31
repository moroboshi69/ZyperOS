CHECKS += check-rg35xxsp-volume
#| the RG35XX SP's volume kept while its line out was held 19.5 dB lower (1.1.2, 1.1.3-rc.1), moved
#| once at the first start (`src/device/rg35xxsp_volume.h`) over a real database: each of the 21 old
#| steps against both windows in dB, speaker and headphones, never louder from step 6 up and at most
#| 1.4 dB under, the bottom step for 1 to 5; the boost off; the second start moves nothing; a volume
#| the player sets afterwards stays; and a new card keeps the volume it starts at
