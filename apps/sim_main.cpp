// sim: trace-driven buffer pool simulator.
//
//   sim <trace_file> <frames> <policy>      policy = lru | clock | lru2 | arc
//
// On success prints exactly one line to stdout:
//   <policy>,<frames>,<hits>,<misses>,<evictions>,<writebacks>,<hit_ratio>
// Any error goes to stderr with a non-zero exit code and nothing on stdout.
#include <cstdio>
#include <exception>
#include <iostream>
#include <string>

#include "pageforge/buffer_pool.h"
#include "pageforge/output.h"
#include "pageforge/policy_factory.h"
#include "pageforge/trace_reader.h"

namespace {

int Usage() {
  std::cerr << "usage: sim <trace_file> <frames> <policy>\n"
               "  frames : positive integer (1.."
            << pageforge::kMaxFrames
            << ")\n"
               "  policy : lru | clock | lru2 | arc\n";
  return 2;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace pageforge;
  if (argc != 4) return Usage();

  const std::string trace_path = argv[1];
  const std::string frames_text = argv[2];
  const std::string policy_name = argv[3];

  std::size_t frames = 0;
  if (!ParseFrames(frames_text, frames)) {
    std::cerr << "sim: invalid frame count '" << frames_text << "'\n";
    return Usage();
  }
  if (!IsKnownPolicy(policy_name)) {
    std::cerr << "sim: unknown policy '" << policy_name << "'\n";
    return Usage();
  }

  try {
    const std::vector<TraceAccess> trace = ReadTraceFile(trace_path);
    BufferPool pool(frames, MakePolicy(policy_name, frames));
    for (const TraceAccess& a : trace) pool.Access(a.page, a.type);

    const BufferStats& s = pool.Stats();
    if (s.Accesses() != trace.size() || s.evictions > s.misses || s.writebacks > s.evictions) {
      std::cerr << "sim: internal statistics check failed\n";
      return 3;
    }
    const std::string line = FormatBufferLine(policy_name, frames, s) + "\n";
    UseBinaryStdout();
    std::fwrite(line.data(), 1, line.size(), stdout);
    return std::fflush(stdout) == 0 ? 0 : 1;
  } catch (const InputError& e) {
    std::cerr << "sim: " << e.what() << "\n";
    return 1;
  } catch (const std::exception& e) {
    std::cerr << "sim: internal error: " << e.what() << "\n";
    return 3;
  }
}
