#include <catch2/catch.hpp>
#include <harness/TestHarness/ConsoleTickets.h>

using TestHarness::ConsoleTickets;

TEST_CASE("A console result survives a reply the caller never received", "[harness]")
{
    // The caller polls for the line's result; one poll's reply is lost (its client timed out during a long frame,
    // the cell load after a coc). Its next poll on a new connection must still read the line as run.
    ConsoleTickets tickets;
    const auto id = tickets.Expect("coc Riverwood", 0);
    CHECK_FALSE(tickets.Result(id));

    auto ticket = tickets.Claim("COC Riverwood");
    REQUIRE(ticket);
    ticket->Output = {"loaded"};
    tickets.Ran(std::move(*ticket));

    const auto lost = tickets.Result(id); // answered into a closed connection
    REQUIRE(lost);
    const auto again = tickets.Result(id);
    REQUIRE(again);
    CHECK(*again == std::vector<std::string>{"loaded"});
}

TEST_CASE("A console line goes to the first ticket waiting for its text", "[harness]")
{
    ConsoleTickets tickets;
    const auto first = tickets.Expect("tgm", 0);
    const auto second = tickets.Expect("tgm", 0);
    CHECK_FALSE(tickets.Claim("tcl"));
    auto ticket = tickets.Claim("tgm");
    REQUIRE(ticket);
    CHECK(ticket->Id == first);
    tickets.Ran(std::move(*ticket));
    CHECK(tickets.Result(first));
    CHECK_FALSE(tickets.Result(second));
}

TEST_CASE("Console results are kept for the last tickets only", "[harness]")
{
    ConsoleTickets tickets;
    const auto oldest = tickets.Expect("tgm", 0);
    for (size_t i = 0; i <= ConsoleTickets::kKept; ++i)
    {
        if (i)
            tickets.Expect("tgm", 0);
        auto ticket = tickets.Claim("tgm");
        REQUIRE(ticket);
        tickets.Ran(std::move(*ticket));
    }
    CHECK_FALSE(tickets.Result(oldest));
    CHECK(tickets.Result(oldest + ConsoleTickets::kKept));
}
