#ifndef BLOCKRING_H_
#define BLOCKRING_H_

#include <stdint.h>

// Keeps count of the blocks between the one that makes the sound and the output that plays it.
//
// The output plays one block after the other, round and round. In the usual way the next one is made
// while one is played, so each has to be ready within its own 2.9 ms. Further ahead a few that take
// longer do not matter, as long as the others make up for them. What is heard comes later by as much.
class BlockRing
{
  public:
    static constexpr int kBlocks = 6;
    static constexpr int kMaxAhead = kBlocks - 1;
    static constexpr int kMostAtOnce = kBlocks + 2;

    void setAhead(int blocks) { ahead = blocks < 1 ? 1 : blocks > kMaxAhead ? kMaxAhead : blocks; }

    // Where the output is now. At least once in kBlocks
    void onPlaying(int block)
    {
        distance -= (block - playing + kBlocks) % kBlocks;
        playing = block;
    }
    bool isWanted() const { return distance <= ahead; }
    bool isLate() const { return distance <= 0; } // the output is there already
    // One has been made: returns where it goes. Call onPlaying() right before
    int onMade()
    {
        if (distance <= 0)
        {
            late = late + 1; // the output was there first
        }
        const int place = (playing + distance + 2 * kBlocks) % kBlocks;
        distance++;
        if (distance < -1)
        {
            distance = 0; // too far behind to make up for it
        }
        return place;
    }

    uint32_t getLate() const { return late; }

  private:
    int playing = 0;
    int distance = 2; // from there to the next one to be made: at first there is silence in the ring
    volatile int ahead = 1;
    volatile uint32_t late = 0;
};

#endif
