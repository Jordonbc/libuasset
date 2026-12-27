// SPDX-License-Identifier: MPL-2.0

#include <rapidcheck.h>
#include <rapidcheck/state.h>

#include "support/core/synthetic_buffer.h"

int main() {
    const bool passed =
        rc::check("model.synthetic_buffer: push, pop and clear stay equivalent to the model", [] {
            test_fixtures::BufferModel model;
            test_fixtures::BufferSut sut;
            rc::state::check(model, sut,
                             rc::state::gen::execOneOfWithArgs<
                                 test_fixtures::Push<test_fixtures::BufferSut>,
                                 test_fixtures::Pop<test_fixtures::BufferSut>,
                                 test_fixtures::Clear<test_fixtures::BufferSut>>());
        });
    return passed ? 0 : 1;
}
