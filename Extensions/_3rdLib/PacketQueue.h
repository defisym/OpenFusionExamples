#pragma once

#include <mutex>
#include <queue>

extern "C" {
#include <libavcodec/packet.h>
}

// get(): 0 = finished, 1 = packet, 2 = waiting. Keep states distinct from errors.
constexpr auto QUEUE_WAITING = 2;

class PacketQueue {
private:
	std::mutex mutex;
	std::queue<AVPacket> queue;
	bool bReadFinish = false;

public:
	~PacketQueue() {
		flush();
	}

	void finish() {
		std::lock_guard lock(mutex);
		bReadFinish = true;
	}

	void flush() {
		std::lock_guard lock(mutex);
		while (!queue.empty()) {
			av_packet_unref(&queue.front());
			queue.pop();
		}
		bReadFinish = false;
	}

	bool put(AVPacket* pPacket) {
		std::lock_guard lock(mutex);
		auto& pkt = queue.emplace();
		av_packet_move_ref(&pkt, pPacket);
		return true;
	}

	// On an empty queue the caller reads more input itself.
	int get(AVPacket* pPacket) {
		std::lock_guard lock(mutex);
		if (queue.empty()) return bReadFinish ? 0 : QUEUE_WAITING;

		av_packet_unref(pPacket);
		av_packet_move_ref(pPacket, &queue.front());
		queue.pop();
		return 1;
	}
};
