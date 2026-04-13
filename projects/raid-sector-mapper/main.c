#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LEVEL_LENGTH 3
#define MAX_FILENAME_LENGTH 256

typedef enum {
    RAID_LEVEL_INVALID = 0,
    RAID_LEVEL_0,
    RAID_LEVEL_01,
    RAID_LEVEL_10,
    RAID_LEVEL_4,
    RAID_LEVEL_5
} RaidLevel;

typedef struct {
    RaidLevel level;
    int disk_count;
    int chunk_size;
    int sectors_per_disk;
    char output_filename[MAX_FILENAME_LENGTH];
} RaidConfig;

static RaidLevel parse_raid_level(const char *level_text) {
    if (strcmp(level_text, "0") == 0) {
        return RAID_LEVEL_0;
    }
    if (strcmp(level_text, "01") == 0) {
        return RAID_LEVEL_01;
    }
    if (strcmp(level_text, "10") == 0) {
        return RAID_LEVEL_10;
    }
    if (strcmp(level_text, "4") == 0) {
        return RAID_LEVEL_4;
    }
    if (strcmp(level_text, "5") == 0) {
        return RAID_LEVEL_5;
    }

    return RAID_LEVEL_INVALID;
}

static bool validate_config(const RaidConfig *config) {
    if (config->level == RAID_LEVEL_INVALID) {
        return false;
    }

    if (config->disk_count < 2 || config->disk_count > 16) {
        return false;
    }

    if (config->chunk_size < 1) {
        return false;
    }

    if (config->sectors_per_disk <= 1) {
        return false;
    }

    if (config->level == RAID_LEVEL_0) {
        if (config->chunk_size > 16) {
            return false;
        }
    } else if (config->chunk_size != 1) {
        return false;
    }

    if (config->sectors_per_disk % config->chunk_size != 0) {
        return false;
    }

    if ((config->level == RAID_LEVEL_01 || config->level == RAID_LEVEL_10) &&
        (config->disk_count < 2 || config->disk_count % 2 != 0)) {
        return false;
    }

    if ((config->level == RAID_LEVEL_4 || config->level == RAID_LEVEL_5) &&
        config->disk_count <= 2) {
        return false;
    }

    return true;
}

static bool read_config(RaidConfig *config) {
    char level_text[MAX_LEVEL_LENGTH];

    if (scanf("%2s %d %d %d %255s",
              level_text,
              &config->disk_count,
              &config->chunk_size,
              &config->sectors_per_disk,
              config->output_filename) != 5) {
        return false;
    }

    config->level = parse_raid_level(level_text);
    return validate_config(config);
}

static void write_header(FILE *output, int disk_count) {
    fputc('\t', output);
    for (int disk = 0; disk < disk_count; ++disk) {
        fprintf(output, "Disk%d", disk);
        if (disk < disk_count - 1) {
            fputc('\t', output);
        }
    }
    fputc('\n', output);
}

static uint64_t map_raid0_sector(const RaidConfig *config, int stripe, int disk) {
    int chunk_row = stripe / config->chunk_size;
    int offset_in_chunk = stripe % config->chunk_size;
    uint64_t chunk_index = (uint64_t) chunk_row * (uint64_t) config->disk_count + (uint64_t) disk;

    return chunk_index * (uint64_t) config->chunk_size + (uint64_t) offset_in_chunk;
}

static uint64_t map_mirrored_sector(int stripe, int group_id, int group_count) {
    return (uint64_t) stripe * (uint64_t) group_count + (uint64_t) group_id;
}

static int raid5_parity_disk(int stripe, int disk_count) {
    return disk_count - 1 - (stripe % disk_count);
}

static int raid5_data_index(int disk, int parity_disk, int disk_count) {
    if (disk > parity_disk) {
        return disk - parity_disk - 1;
    }

    return disk + disk_count - parity_disk - 1;
}

static void write_sector_value(FILE *output, uint64_t sector) {
    fprintf(output, "%" PRIu64, sector);
}

static void write_cell(FILE *output, const RaidConfig *config, int stripe, int disk) {
    switch (config->level) {
        case RAID_LEVEL_0:
            write_sector_value(output, map_raid0_sector(config, stripe, disk));
            break;

        case RAID_LEVEL_01: {
            int group_count = config->disk_count / 2;
            int group_id = disk % group_count;
            write_sector_value(output, map_mirrored_sector(stripe, group_id, group_count));
            break;
        }

        case RAID_LEVEL_10: {
            int group_count = config->disk_count / 2;
            int group_id = disk / 2;
            write_sector_value(output, map_mirrored_sector(stripe, group_id, group_count));
            break;
        }

        case RAID_LEVEL_4:
            if (disk == config->disk_count - 1) {
                fputc('P', output);
            } else {
                uint64_t sector = (uint64_t) stripe * (uint64_t) (config->disk_count - 1) + (uint64_t) disk;
                write_sector_value(output, sector);
            }
            break;

        case RAID_LEVEL_5: {
            int parity_disk = raid5_parity_disk(stripe, config->disk_count);
            if (disk == parity_disk) {
                fputc('P', output);
            } else {
                int data_index = raid5_data_index(disk, parity_disk, config->disk_count);
                uint64_t sector = (uint64_t) stripe * (uint64_t) (config->disk_count - 1) + (uint64_t) data_index;
                write_sector_value(output, sector);
            }
            break;
        }

        case RAID_LEVEL_INVALID:
        default:
            fputc('X', output);
            break;
    }
}

static bool write_mapping_file(const RaidConfig *config) {
    FILE *output = fopen(config->output_filename, "w");
    if (output == NULL) {
        return false;
    }

    write_header(output, config->disk_count);

    for (int stripe = 0; stripe < config->sectors_per_disk; ++stripe) {
        fprintf(output, "Stripe%d", stripe);

        for (int disk = 0; disk < config->disk_count; ++disk) {
            fputc('\t', output);
            write_cell(output, config, stripe, disk);
        }

        fputc('\n', output);
    }

    return fclose(output) == 0;
}

int main(void) {
    RaidConfig config;

    if (!read_config(&config)) {
        return EXIT_FAILURE;
    }

    if (!write_mapping_file(&config)) {
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
