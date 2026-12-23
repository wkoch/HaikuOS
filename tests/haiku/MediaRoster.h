#pragma once
#include "MediaTypes.h"
class BMediaRoster {
public:
    static BMediaRoster* Roster(status_t* out);
    static BMediaRoster* CurrentRoster();
    status_t GetAudioInput(media_node* out);
    status_t GetFreeOutputsFor(const media_node& node, media_output* out, int32 want,
        int32* count, media_type type);
    status_t ReleaseNode(const media_node& node);
    status_t StartNode(const media_node& node, uint32 at);
};
