            // AVA OS — Create: what the timeline shows, and how the band behaves. The body of the "..." menu beside
            // TAKE TURNS on the score's header (drawn inside drawComposer > drawScore).
            ImGui::TextDisabled("THE TIMELINE");
            if (ImGui::MenuItem("The next two minutes", nullptr, ahead)) { gScoreView = 2; }
            if (ImGui::MenuItem("The whole piece", nullptr, !ahead)) { gScoreView = 1; }
            ImGui::Separator();
            if (ImGui::MenuItem("Loop the piece", nullptr, gPieceLoop)) { gPieceLoop = !gPieceLoop; savePiece(); }
            ImGui::Separator();
            ImGui::TextDisabled("TAKING TURNS");
            ImGui::BeginDisabled(!gBand.on);
            ImGui::SetNextItemWidth(150);
            if (ImGui::SliderFloat("each turn", &gBand.turnSec, 8, 60, "%.0f s")) gBand.replan();
            if (ImGui::IsItemDeactivated()) saveLive();
            float give = 100 * gBand.give;
            ImGui::SetNextItemWidth(150);
            if (ImGui::SliderFloat("room for you", &give, 0, 100, "%.0f%%")) gBand.give = give / 100;
            if (ImGui::IsItemDeactivated()) saveLive();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("how far the instruments step back when you play or sing into the mic");
            if (ImGui::MenuItem("Answer me when I stop", nullptr, gBand.answers)) { gBand.answers = !gBand.answers; saveLive(); }
            if (ImGui::MenuItem("Pause together now and then", nullptr, gBand.breaths)) { gBand.breaths = !gBand.breaths; gBand.replan(); saveLive(); }
            ImGui::EndDisabled();
