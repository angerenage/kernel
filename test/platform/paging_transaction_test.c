#include <signal.h>

#include <criterion/criterion.h>

#include "../../platforms/paging_transaction.h"

Test(paging_transaction, commit_release_failure_is_fatal, .signal = SIGABRT) {
	struct paging_transaction transaction = {0};
	transaction.inline_count = 1u;
	transaction.inline_records[0].commit_free = (struct pmm_extent){.address = 0x1000u, .size = 0x1000u};
	paging_transaction_commit(&transaction);
}

Test(paging_transaction, abort_release_failure_is_fatal, .signal = SIGABRT) {
	struct paging_transaction transaction = {0};
	transaction.inline_count = 1u;
	transaction.inline_records[0].rollback_free = (struct pmm_extent){.address = 0x1000u, .size = 0x1000u};
	paging_transaction_abort(&transaction);
}
