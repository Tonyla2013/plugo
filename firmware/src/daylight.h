#pragma once

// Minutes from clock noon (12:00) so curve peaks follow sunrise/sunset midpoint.
int daylightShiftMinutes(float lat, float lon);