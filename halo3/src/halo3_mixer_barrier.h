// halo3 - where XAudio's mixing threads wait for each other, with a wait that sleeps.
//
// Each thread sets its byte in a shared 64-bit word. The one that finds every byte there clears the word, and the others
// wait for that. The game spins; with a 20 us sleep in the spin the two mixers still woke up thousands of times a
// second in fights, each time taking the core from the game's main thread.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>

namespace halo3 {

class MixerBarrier {
 public:
  /**
   * @param word the shared word, 8 bytes aligned
   * @param own the byte of this thread, 0 to 7
   * @param everyone the word once every participant has come, as it is in memory
   */
  void Arrive(uint8_t* word, uint32_t own, uint64_t everyone) {
    auto* const whole = reinterpret_cast<uint64_t*>(word);
    __atomic_store_n(word + own, uint8_t(1), __ATOMIC_SEQ_CST);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    Round round = Look(whole, everyone);
    if (round == Round::kOpen) {
      // Counted before the next look at the word: whoever ends the round after that look sees it.
      sleeping_.fetch_add(1, std::memory_order_seq_cst);
      {
        std::unique_lock lock(mutex_);
        while ((round = Look(whole, everyone)) == Round::kOpen) {
          wake_.wait_for(lock, std::chrono::milliseconds(1));  // the limit: in case something else clears the word
        }
      }
      sleeping_.fetch_sub(1, std::memory_order_seq_cst);
    }
    if (round == Round::kEndedHere && sleeping_.load(std::memory_order_seq_cst)) {
      { std::lock_guard lock(mutex_); }  // a thread between its look and its sleep is asleep after this
      wake_.notify_all();
    }
  }

 private:
  enum class Round { kOpen, kOver, kEndedHere };

  /** Where this round is. The thread that finds everyone there ends it, by clearing the word. */
  static Round Look(uint64_t* whole, uint64_t everyone) {
    uint64_t seen = __atomic_load_n(whole, __ATOMIC_SEQ_CST);
    if (seen == everyone &&
        __atomic_compare_exchange_n(whole, &seen, uint64_t(0), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
      return Round::kEndedHere;
    }
    return seen == 0 || seen == everyone ? Round::kOver : Round::kOpen;
  }

  std::mutex mutex_;
  std::condition_variable wake_;
  std::atomic<int> sleeping_{0};
};

}  // namespace halo3
