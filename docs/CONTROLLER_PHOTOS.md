# Handheld controller photos

The controller gallery downloads front views on demand through the existing controller image cache. It uses vector artwork when a photo is unavailable. The application does not bundle these photos.

| Device | Source |
| --- | --- |
| ROG Ally | [ASUS ROG Ally (2023)](https://rog.asus.com/gaming-handhelds/rog-ally/rog-ally-2023/) |
| ROG Ally X | [ASUS ROG Ally X (2024)](https://rog.asus.com/gaming-handhelds/rog-ally/rog-ally-x-2024/) |
| Steam Deck | [Steam Deck (front)](https://commons.wikimedia.org/wiki/File:Steam_Deck_(front).png) by Liam Dawe / GamingOnLinux, PNG version by VulcanSphere, [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). The downloaded image is unmodified. |

The image URLs are in `src/model/controller_pictures.hpp`. The two Ally revisions use separate cache IDs. When handheld mode is enabled, firmware identification can supply the picture for the first local Xbox-compatible controller if its model is ambiguous.
