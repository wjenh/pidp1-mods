# Was a pidp1-mods PDP-1 even historically possible?

Absolutely.

While some have stated that no one could have afforded one, that is totally incorrect.
Had the PDP-1 not been obsoleted so quickly, one certainly would have been built.
See some comparisons with other systems built at MIT at the time below.

## Target System Configuration & Historical Costs

The software releases and modifications in this suite target a fully optioned, maxed-out DEC PDP-1 configuration.
Below is the historical retail pricing based on official DEC F-12 (1964) and F-62 (1965) price lists.

| Component / Upgrade | Model Number | Historical Cost (1964 USD) | Description & Architectural Role |
| :--- | :--- | :--- | :--- |
| **PDP-1 System & Base Core** | Base System | $200,000 | Main processor, console typewriter, paper tape I/O, and first 32KW (8 banks) of core memory. |
| **Additional Core Memory** | Type 12 | $160,000 | Remaining 32KW of core memory to reach the architectural maximum limit of 16 memory banks (64KW total). |
| **Memory Extension Control** | Type 15 | $10,000 | Required hardware controller handling the bank-switching logic for the 16-bank memory space. |
| **Parallel Magnetic Drum** | Type 23B | $73,400 | High-speed parallel drum system utilized for rapid page swapping and display caching. |
| **Precision CRT Display** | Type 340 | $28,600 | Advanced main incremental vector graphics display subsystem. |
| **Character Generator** | Type 342 | $7,700 | Hardware symbol generator expansion for the Type 340 display; handles stroke-generated text. |
| **Display Subroutine Option** | Type 347 | $4,258 | Adds hardware support for display jumps (`DJS` / `DJP`) enabling nested graphical display files. |
| **High-Speed Light Pen** | Type 370 | $1,625 | Fiber-optic/photomultiplier light pen designed for low-latency vector tracking. |
| **Microtape Control** | Type 550 | $9,400 | Direct 18-bit interface controller for block-addressable Microtape operations. |
| **Dual Microtape Transports** | Type 555 (×2) | $14,800 | Two dual-drive cabinets providing a total of 4 physical, bi-directional tape drives ($7,400 each). |
| **8-Line Terminal Multiplexer** | Type 630 (DCS) | $14,200 | 8 serial teletype connections for multi-user time-sharing. |
| **CalComp Plotter** | CalComp 565 | $8,900 | 12" digital incremental drum plotter and interface. |
| **Grand Total Cost** | **Fully Loaded** | **$532,883** | **Equivalent to roughly $5.5M in modern currency valuation.** |

# The reality

By comparison, MIT Lincoln Laboratory's TX-0 cost about $1M and the TX-2 about $3M at the time (roughly $10M–$12M and $30M–$35M today). A fully loaded `pidp1-mods` PDP-1 was clearly plausible—pocket change for DARPA.

What else this budget would have bought in 1964–1965:
- 1 IBM 1401 purchased outright (with ~\$160K left over), or 6+ years of leasing one
- 2 IBM System/360 Model 30s with roughly $60K to $140K left over for peripherals (depending on memory specs)
- 1 baseline IBM System/360 Model 40 or entry-level Model 50
- 28 to 29 base DEC PDP-8 minicomputers
- 1 (yes, ONE) complete IBM 2250 Graphics Display workstation with controller (~$280K), with enough left over to almost buy a second

