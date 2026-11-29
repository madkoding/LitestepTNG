// See VideoLogic.h.
#include "VideoLogic.h"

namespace VideoLogic {
    Rect Cover(int areaWidth, int areaHeight, int videoWidth, int videoHeight) {
        Rect whole = { 0, 0, areaWidth > 0 ? areaWidth : 0, areaHeight > 0 ? areaHeight : 0 };
        if (areaWidth <= 0 || areaHeight <= 0 || videoWidth <= 0 || videoHeight <= 0) {
            return whole;
        }
        // Compare the shapes without dividing: video wider than the area <=> vw * ah > aw * vh.
        const long long videoByArea = (long long)videoWidth * areaHeight;
        const long long areaByVideo = (long long)areaWidth * videoHeight;
        int width = areaWidth, height = areaHeight;
        if (videoByArea > areaByVideo) {
            // Wider: the height fits, the width hangs over. Rounded up, so nothing shows.
            width = int((videoByArea + videoHeight - 1) / videoHeight);
        } else if (videoByArea < areaByVideo) {
            height = int((areaByVideo + videoWidth - 1) / videoWidth);
        }
        Rect out;
        out.left = -(width - areaWidth) / 2;
        out.top = -(height - areaHeight) / 2;
        out.right = out.left + width;
        out.bottom = out.top + height;
        return out;
    }
}
