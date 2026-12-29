# Note

The rows named "address translations" in `steps.jsonl` and in `tables.md` came from a read
8 KB away from a book object. That read was removed because it is undefined behaviour in C++.
Those rows are withdrawn. The "nothing" and "data" rows only read memory the book owns.
The TLB share in the report now rests only on the page-table walk counters.
