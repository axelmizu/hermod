// Making up strong passwords that follow a page's rules: the minlength and
// maxlength of its fields, and its passwordrules attribute, where it says
// what a password needs (https://developer.apple.com/password-rules/).
#pragma once

#include <QString>
#include <QStringList>

namespace NewPassword {

struct Rules
{
    int min = 0;
    int max = 0;            // 0: the page doesn't say
    QStringList required;   // sets of characters; at least one from each
    QString allowed;        // what else may be in it; with required empty too, anything
    int maxConsecutive = 0; // how often the same character may follow itself
};

// "minlength: 12; required: lower; required: digit; allowed: [-_.]". What
// can't be understood is left out.
Rules parse(const QString &text);

// Passwords that follow the rules, each made up by itself, the best kind
// first: a pattern the page has may only take some of them. None if the
// rules leave no room for a strong one (a PIN, or 6 characters at most).
QStringList make(const Rules &rules);

} // namespace NewPassword
