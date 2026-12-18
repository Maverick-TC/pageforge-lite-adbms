// Input parsing and validation (trace files, operation files, frame counts).
#include <gtest/gtest.h>

#include <limits>
#include <sstream>

#include "pageforge/ops_reader.h"
#include "pageforge/output.h"
#include "pageforge/trace_reader.h"

using namespace pageforge;

TEST(TraceReader, SkipsCommentsBlankLinesAndHandlesCrlfAndTabs) {
  std::istringstream in("# header\n\n1 R\r\n  2\tW  \n   # indented comment\n3 r\n4 w\n");
  const auto t = ParseTrace(in, "mem");
  ASSERT_EQ(t.size(), 4u);
  EXPECT_EQ(t[0].page, 1u);
  EXPECT_EQ(t[0].type, AccessType::kRead);
  EXPECT_EQ(t[1].page, 2u);
  EXPECT_EQ(t[1].type, AccessType::kWrite);
  EXPECT_EQ(t[3].type, AccessType::kWrite);
}

TEST(TraceReader, RejectsMalformedLinesWithLineNumber) {
  const char* bad[] = {"1 X\n", "1\n", "1 R extra\n", "-1 R\n", "abc R\n", "99999999999999999999999 R\n"};
  for (const char* text : bad) {
    std::istringstream in(std::string("# ok\n") + text);
    try {
      ParseTrace(in, "f.trace");
      ADD_FAILURE() << "accepted: " << text;
    } catch (const InputError& e) {
      EXPECT_NE(std::string(e.what()).find("f.trace:2:"), std::string::npos) << e.what();
    }
  }
}

TEST(TraceReader, MissingFileThrows) {
  EXPECT_THROW(ReadTraceFile("definitely/not/here.trace"), InputError);
}

TEST(OpsReader, ParsesAllOperationTypes) {
  std::istringstream in("# c\nI 5\nG -7\nD 0\nS 10 20\n\n");
  const auto ops = ParseOps(in, "mem");
  ASSERT_EQ(ops.size(), 4u);
  EXPECT_EQ(ops[0].type, OpType::kInsert);
  EXPECT_EQ(ops[1].key, -7);
  EXPECT_EQ(ops[2].type, OpType::kDelete);
  EXPECT_EQ(ops[3].type, OpType::kScan);
  EXPECT_EQ(ops[3].key, 10);
  EXPECT_EQ(ops[3].hi, 20);
  EXPECT_EQ(ops[3].line, 5u);
}

TEST(OpsReader, RejectsBadOperations) {
  const char* bad[] = {"Q 1\n", "I\n", "I 1 2\n", "S 1\n", "G x\n", "i 3\n", "I 9223372036854775808\n"};
  for (const char* text : bad) {
    std::istringstream in(text);
    EXPECT_THROW(ParseOps(in, "mem"), InputError) << text;
  }
}

TEST(NumberParsing, SignedLimits) {
  std::int64_t v = 0;
  EXPECT_TRUE(ParseSigned("-9223372036854775808", v));
  EXPECT_EQ(v, std::numeric_limits<std::int64_t>::min());
  EXPECT_TRUE(ParseSigned("+42", v));
  EXPECT_EQ(v, 42);
  EXPECT_FALSE(ParseSigned("-", v));
  EXPECT_FALSE(ParseSigned("1e3", v));
}

TEST(FrameParsing, AcceptsOnlyPositiveDecimalIntegers) {
  std::size_t f = 0;
  EXPECT_TRUE(ParseFrames("3", f));
  EXPECT_EQ(f, 3u);
  EXPECT_TRUE(ParseFrames("128", f));
  for (const char* bad : {"0", "-1", "3x", "", "1.5", "+3", "99999999999"}) {
    EXPECT_FALSE(ParseFrames(bad, f)) << bad;
  }
}
