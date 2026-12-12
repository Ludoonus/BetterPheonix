// SPDX-License-Identifier: Apache-2.0
const words = require("../labels.json");
module.exports = count => count + " " + (count === 1 ? words.one : words.many);
