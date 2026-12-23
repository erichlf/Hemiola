/*
  MIT License
  Copyright (c) 2021-2022 Erich L Foster
  Permission is hereby granted, free of charge, to any person obtaining a copy
  of this software and associated documentation files (the "Software"), to deal
  in the Software without restriction, including without limitation the rights
  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  copies of the Software, and to permit persons to whom the Software is
  furnished to do so, subject to the following conditions:
  The above copyright notice and this permission notice shall be included in all
  copies or substantial portions of the Software.
  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  SOFTWARE.
*/
#include "DashboardInternal.h"

#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    std::string htmlEscape ( std::string_view text )
    {
        std::string out;
        out.reserve ( text.size() );
        for ( const auto c : text ) {
            switch ( c ) {
                case '&':
                    out += "&amp;";
                    break;
                case '<':
                    out += "&lt;";
                    break;
                case '>':
                    out += "&gt;";
                    break;
                case '"':
                    out += "&quot;";
                    break;
                case '\'':
                    out += "&#39;";
                    break;
                default:
                    out.push_back ( c );
                    break;
            }
        }
        return out;
    }
}  // namespace

std::string hemiola::dashboard::buildPage ( const SettingsForm& form,
                                            const std::vector<UnknownSetting>& unknownKeys,
                                            const std::string& token,
                                            const std::string& effectivePath,
                                            const std::string& targetPath )
{
    std::ostringstream html;
    html << "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Hemiola Settings</title>"
            "<style>"
            "body{font-family:sans-serif;margin:1rem}"
            ".chord-row{display:table-row}"
            "table{border-collapse:collapse}"
            "td{padding:2px 4px}"
            ".error{color:#a00}"
            ".warning{color:#8a5a00}"
            ".hidden-row{display:none}"
            "</style></head><body><h1>Hemiola Settings</h1>";
    html << "<p>Effective settings file: <code>" << htmlEscape ( effectivePath ) << "</code></p>";
    html << "<p>Save target: <code>" << htmlEscape ( targetPath ) << "</code></p>";
    html << "<form method=\"post\" action=\"/api/settings\">";
    html << "<input type=\"hidden\" name=\"token\" value=\"" << htmlEscape ( token ) << "\">";
    html << "<p><label>log_level <input name=\"log_level\" value=\"" << htmlEscape ( form.logLevel )
         << "\"></label></p>";
    html << "<p><label>chord_threshold_ms <input name=\"chord_threshold_ms\" value=\""
         << htmlEscape ( form.threshold ) << "\"></label></p>";
    html << "<p><label>dup <input name=\"dup\" value=\"" << htmlEscape ( form.dup )
         << "\"></label></p>";
    html << "<p><label>plural <input name=\"plural\" value=\"" << htmlEscape ( form.plural )
         << "\"></label></p>";
    html << "<p><label>past <input name=\"past\" value=\"" << htmlEscape ( form.past )
         << "\"></label></p>";
    html << "<h2>Chords</h2>";
    html << "<p><label>Search <input id=\"search\" type=\"search\" "
            "oninput=\"filterRows()\" "
            "onkeydown=\"if(event.key==='Enter'){event.preventDefault();}\"></label>"
            " <button type=\"button\" id=\"add-row\" onclick=\"addRow()\">Add row</button>"
            " <button type=\"submit\">Save</button></p>";
    html << "<table id=\"chords\"><thead><tr><th>Word</th><th>Chord</th><th></th></tr></thead>"
            "<tbody>";
    for ( const auto& row : form.chords ) {
        html << "<tr class=\"chord-row\"><td><input name=\"word\" value=\""
             << htmlEscape ( row.word ) << "\"></td><td><input name=\"chord\" value=\""
             << htmlEscape ( row.chord )
             << "\"></td><td><button type=\"button\" onclick=\"removeRow(this)\">Delete</button>"
                "</td></tr>";
    }
    html << "</tbody></table>";
    if ( !unknownKeys.empty() ) {
        html << "<h2>Other settings (read-only)</h2><dl>";
        for ( const auto& entry : unknownKeys ) {
            html << "<dt>" << htmlEscape ( entry.key ) << "</dt><dd><pre>"
                 << htmlEscape ( entry.renderedValue ) << "</pre></dd>";
        }
        html << "</dl>";
    }
    html << "<p><button type=\"submit\" id=\"save\">Save</button></p>";
    html << "</form>";
    html << "<script>"
            "function filterRows(){var q=document.getElementById('search').value.toLowerCase();"
            "document.querySelectorAll('tr.chord-row').forEach(function(r){"
            "var w=r.querySelector('[name=word]').value.toLowerCase();"
            "var c=r.querySelector('[name=chord]').value.toLowerCase();"
            "r.style.display=(w.indexOf(q)!==-1||c.indexOf(q)!==-1)?'':'none';});}"
            "function addRow(){var t=document.querySelector('#chords tbody');"
            "var tr=document.createElement('tr');tr.className='chord-row';"
            "tr.innerHTML='<td><input name=\"word\"></td><td><input name=\"chord\"></td>"
            "<td><button type=\"button\" onclick=\"removeRow(this)\">Delete</button></td>';"
            "t.prepend(tr);}"
            "function removeRow(b){b.closest('tr').remove();}"
            "</script>";
    html << "</body></html>";
    return html.str();
}

std::string hemiola::dashboard::buildResultPage ( const std::string& title,
                                                  const std::vector<std::string>& warnings,
                                                  const std::string& message )
{
    std::ostringstream html;
    html << "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>" << title
         << "</title></head><body><h1>" << title << "</h1><p>" << htmlEscape ( message ) << "</p>";
    if ( !warnings.empty() ) {
        html << "<ul class=\"warnings\">";
        for ( const auto& warning : warnings ) {
            html << "<li class=\"warning\">" << htmlEscape ( warning ) << "</li>";
        }
        html << "</ul>";
    }
    html << "<p><a href=\"/\">Back to settings</a></p></body></html>";
    return html.str();
}
