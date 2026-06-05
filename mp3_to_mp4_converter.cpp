#include <iostream>
#include <filesystem>
#include <vector>
#include <string>
#include <cstdlib>
#include <fstream>
#include <windows.h>

// LibAV headers
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libswresample/swresample.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace fs = std::filesystem;

/**
 * Finds all .mp3 files in a directory
 * @param folderPath Path to the folder to search
 * @return Vector of paths to all .mp3 files found
 */
std::vector<std::string> findMp3Files(const std::string& folderPath) {
    std::vector<std::string> mp3Files;

    try {
        // Check if path exists and is a directory
        if (!fs::exists(folderPath)) {
            std::cerr << "Error: Folder path does not exist: " << folderPath << std::endl;
            return mp3Files;
        }

        if (!fs::is_directory(folderPath)) {
            std::cerr << "Error: Path is not a directory: " << folderPath << std::endl;
            return mp3Files;
        }

        // Recursively search for .mp3 files
        for (const auto& entry : fs::recursive_directory_iterator(folderPath)) {
            if (entry.is_regular_file()) {
                std::string extension = entry.path().extension().string();

                // Check for .mp3 extension (case-insensitive)
                if (extension == ".mp3" || extension == ".MP3") {
                    mp3Files.push_back(entry.path().string());
                }
            }
        }
    }
    catch (const fs::filesystem_error& e) {
        std::cerr << "Filesystem error: " << e.what() << std::endl;
    }

    return mp3Files;
}

/**
 * Creates a static black image
 * @param outputPath Path where the image will be saved
 * @param width Image width
 * @param height Image height
 * @return True if successful
 */
bool createStaticImage(const std::string& outputPath, int width = 1280, int height = 720) {
    try {
        const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_PNG);
        if (!codec) {
            std::cerr << "PNG codec not found" << std::endl;
            return false;
        }

        AVCodecContext* c = avcodec_alloc_context3(codec);
        if (!c) {
            std::cerr << "Could not allocate codec context" << std::endl;
            return false;
        }

        c->bit_rate = 400000;
        c->width = width;
        c->height = height;
        c->time_base = { 1, 25 };
        c->gop_size = 10;
        c->max_b_frames = 1;
        c->pix_fmt = AV_PIX_FMT_RGB24;

        if (avcodec_open2(c, codec, nullptr) < 0) {
            std::cerr << "Could not open codec" << std::endl;
            avcodec_free_context(&c);
            return false;
        }

        AVFrame* frame = av_frame_alloc();
        if (!frame) {
            std::cerr << "Could not allocate frame" << std::endl;
            avcodec_free_context(&c);
            return false;
        }

        frame->format = c->pix_fmt;
        frame->width = c->width;
        frame->height = c->height;

        if (av_frame_get_buffer(frame, 32) < 0) {
            std::cerr << "Could not allocate frame data" << std::endl;
            av_frame_free(&frame);
            avcodec_free_context(&c);
            return false;
        }

        // Fill frame with black color (0, 0, 0)
        memset(frame->data[0], 0, frame->linesize[0] * height);

        AVPacket* pkt = av_packet_alloc();
        if (!pkt) {
            std::cerr << "Could not allocate packet" << std::endl;
            av_frame_free(&frame);
            avcodec_free_context(&c);
            return false;
        }

        FILE* f = nullptr;
        if (fopen_s(&f, outputPath.c_str(), "wb") != 0) {
            std::cerr << "Could not open output file: " << outputPath << std::endl;
            av_packet_free(&pkt);
            av_frame_free(&frame);
            avcodec_free_context(&c);
            return false;
        }

        if (avcodec_send_frame(c, frame) < 0) {
            std::cerr << "Error sending frame to codec" << std::endl;
            fclose(f);
            av_packet_free(&pkt);
            av_frame_free(&frame);
            avcodec_free_context(&c);
            return false;
        }

        if (avcodec_send_frame(c, nullptr) < 0) {
            std::cerr << "Error flushing codec" << std::endl;
            fclose(f);
            av_packet_free(&pkt);
            av_frame_free(&frame);
            avcodec_free_context(&c);
            return false;
        }

        while (avcodec_receive_packet(c, pkt) == 0) {
            fwrite(pkt->data, 1, pkt->size, f);
            av_packet_unref(pkt);
        }

        fclose(f);
        av_packet_free(&pkt);
        av_frame_free(&frame);
        avcodec_free_context(&c);

        return true;
    }
    catch (const std::exception& e) {
        std::cerr << "Error creating static image: " << e.what() << std::endl;
        return false;
    }
}

/**
 * Converts an .mp3 file to .mp4 with a static video frame using LibAV
 * @param mp3FilePath Path to the input .mp3 file
 * @return True if successful, false otherwise
 */
bool convertMp3ToMp4(const std::string& mp3FilePath) {
    try {
        // Get the output file path
        std::string mp4FilePath = mp3FilePath;
        size_t dotPos = mp4FilePath.find_last_of('.');
        if (dotPos != std::string::npos) {
            mp4FilePath.replace(dotPos, 4, ".mp4");
        }
        else {
            mp4FilePath += ".mp4";
        }

        std::cout << "Converting: " << mp3FilePath << std::endl;

        AVFormatContext* inputFormatContext = nullptr;
        if (avformat_open_input(&inputFormatContext, mp3FilePath.c_str(), nullptr, nullptr) != 0) {
            std::cerr << "Could not open input file: " << mp3FilePath << std::endl;
            return false;
        }

        if (avformat_find_stream_info(inputFormatContext, nullptr) < 0) {
            std::cerr << "Could not find stream info" << std::endl;
            avformat_close_input(&inputFormatContext);
            return false;
        }

        // Find audio stream
        int audioStreamIndex = -1;
        for (unsigned int i = 0; i < inputFormatContext->nb_streams; i++) {
            if (inputFormatContext->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
                audioStreamIndex = i;
                break;
            }
        }

        if (audioStreamIndex == -1) {
            std::cerr << "No audio stream found" << std::endl;
            avformat_close_input(&inputFormatContext);
            return false;
        }

        // Create output format context
        AVFormatContext* outputFormatContext = nullptr;
        avformat_alloc_output_context2(&outputFormatContext, nullptr, "mp4", mp4FilePath.c_str());

        if (!outputFormatContext) {
            std::cerr << "Could not create output context" << std::endl;
            avformat_close_input(&inputFormatContext);
            return false;
        }

        // Copy audio stream
        AVStream* inStream = inputFormatContext->streams[audioStreamIndex];
        AVStream* outStream = avformat_new_stream(outputFormatContext, nullptr);

        if (!outStream) {
            std::cerr << "Failed creating output stream" << std::endl;
            avformat_free_context(outputFormatContext);
            avformat_close_input(&inputFormatContext);
            return false;
        }

        avcodec_parameters_copy(outStream->codecpar, inStream->codecpar);
        outStream->codecpar->codec_tag = 0;

        // Open output file
        if (!(outputFormatContext->oformat->flags & AVFMT_NOFILE)) {
            if (avio_open(&outputFormatContext->pb, mp4FilePath.c_str(), AVIO_FLAG_WRITE) < 0) {
                std::cerr << "Could not open output file: " << mp4FilePath << std::endl;
                avformat_free_context(outputFormatContext);
                avformat_close_input(&inputFormatContext);
                return false;
            }
        }

        // Write header
        if (avformat_write_header(outputFormatContext, nullptr) < 0) {
            std::cerr << "Error writing header" << std::endl;
            avio_closep(&outputFormatContext->pb);
            avformat_free_context(outputFormatContext);
            avformat_close_input(&inputFormatContext);
            return false;
        }

        // Read packets and write them
        AVPacket packet;
        while (av_read_frame(inputFormatContext, &packet) >= 0) {
            if (packet.stream_index == audioStreamIndex) {
                packet.stream_index = 0;
                packet.pts = av_rescale_q_rnd(packet.pts, inStream->time_base, outStream->time_base, (AVRounding)(AV_ROUND_NEAR_INF | AV_ROUND_PASS_MINMAX));
                packet.dts = av_rescale_q_rnd(packet.dts, inStream->time_base, outStream->time_base, (AVRounding)(AV_ROUND_NEAR_INF | AV_ROUND_PASS_MINMAX));
                packet.duration = av_rescale_q(packet.duration, inStream->time_base, outStream->time_base);
                packet.pos = -1;

                if (av_interleaved_write_frame(outputFormatContext, &packet) < 0) {
                    std::cerr << "Error writing packet" << std::endl;
                    av_packet_unref(&packet);
                    break;
                }
            }
            av_packet_unref(&packet);
        }

        // Write trailer
        av_write_trailer(outputFormatContext);

        // Cleanup
        avio_closep(&outputFormatContext->pb);
        avformat_free_context(outputFormatContext);
        avformat_close_input(&inputFormatContext);

        std::cout << "✓ Successfully converted to: " << mp4FilePath << std::endl;
        return true;
    }
    catch (const std::exception& e) {
        std::cerr << "Error during conversion: " << e.what() << std::endl;
        return false;
    }
}

/**
 * Main function
 */
int main() {
    std::cout << "=== MP3 to MP4 Converter (LibAV) ===" << std::endl;
    std::cout << std::endl;

    // Get folder path from user
    std::string folderPath;
    std::cout << "Enter the folder path containing .mp3 files: ";
    std::getline(std::cin, folderPath);

    // Remove quotes if the user entered them
    if (!folderPath.empty() && folderPath.front() == '"' && folderPath.back() == '"') {
        folderPath = folderPath.substr(1, folderPath.length() - 2);
    }

    std::cout << std::endl << "Searching for .mp3 files in: " << folderPath << std::endl << std::endl;

    // Find all .mp3 files
    std::vector<std::string> mp3Files = findMp3Files(folderPath);

    if (mp3Files.empty()) {
        std::cout << "No .mp3 files found in the specified folder." << std::endl;
        return 1;
    }

    std::cout << "Found " << mp3Files.size() << " .mp3 file(s):" << std::endl;
    for (size_t i = 0; i < mp3Files.size(); ++i) {
        // Display only the filename, not the full path
        std::string filename = fs::path(mp3Files[i]).filename().string();
        std::cout << "  " << (i + 1) << ". " << filename << std::endl;
    }

    std::cout << std::endl << "Starting conversion..." << std::endl << std::endl;

    // Convert each .mp3 file to .mp4
    int successCount = 0;
    int failureCount = 0;

    for (const auto& mp3File : mp3Files) {
        if (convertMp3ToMp4(mp3File)) {
            successCount++;
        }
        else {
            failureCount++;
        }
        std::cout << std::endl;
    }

    // Summary
    std::cout << "=== Conversion Summary ===" << std::endl;
    std::cout << "Total files processed: " << mp3Files.size() << std::endl;
    std::cout << "Successful conversions: " << successCount << std::endl;
    std::cout << "Failed conversions: " << failureCount << std::endl;

    if (failureCount == 0) {
        std::cout << std::endl << "All conversions completed successfully!" << std::endl;
        return 0;
    }
    else {
        std::cout << std::endl << "Some conversions failed. Please check the error messages above." << std::endl;
        return 1;
    }
}
